// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ScreenShare.h"

#include "Channel.h"
#include "ClientUser.h"
#include "Log.h"
#include "MainWindow.h"
#include "Mumble.pb.h"
#include "QtUtils.h"
#include "Global.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtGui/QAction>
#include <QtGui/QDesktopServices>
#include <QtGui/QIcon>
#include <QtNetwork/QLocalSocket>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtWidgets/QToolBar>

namespace {
constexpr int CodeTimeoutMs           = 15000;
constexpr int HttpTimeoutMs           = 10000;
constexpr int HelperRetryIntervalMs   = 300;
constexpr int HelperMaxConnectRetries = 60; // ~18 s: QtWebEngine can take a while on first start
constexpr int MaxHelperLineBytes      = 64 * 1024;

const QString AuthPrefix   = QStringLiteral("lkauth:");
const QString LinkScheme   = QStringLiteral("mumble-share");
const QString BrowserLabel = QStringLiteral("Watch in your browser");
} // namespace

ScreenShare::ScreenShare(MainWindow *mw, QToolBar *toolbar, QAction *before)
	: QObject(mw), m_net(new QNetworkAccessManager(this)), m_helper(new QLocalSocket(this)) {
	m_shareAction = new QAction(QIcon(QStringLiteral(":/screenshare/share.svg")), tr("Share screen"), this);
	m_shareAction->setObjectName(QStringLiteral("qaScreenShare"));
	m_shareAction->setCheckable(true);

	m_watchAction = new QAction(QIcon(QStringLiteral(":/screenshare/watch.svg")), tr("Watch screens"), this);
	m_watchAction->setObjectName(QStringLiteral("qaScreenWatch"));
	m_watchAction->setCheckable(true);

	toolbar->insertAction(before, m_shareAction);
	toolbar->insertAction(before, m_watchAction);
	toolbar->insertSeparator(before);

	connect(m_shareAction, &QAction::triggered, this, [this]() { toggle(Mode::Share); });
	connect(m_watchAction, &QAction::triggered, this, [this]() { toggle(Mode::View); });

	m_codeTimer.setSingleShot(true);
	m_codeTimer.setInterval(CodeTimeoutMs);
	connect(&m_codeTimer, &QTimer::timeout, this, [this]() {
		if (m_phase == Phase::WaitingForCode)
			fail(tr("the server never sent the sign-in code. Is the token service running?"));
	});

	m_retryTimer.setSingleShot(true);
	m_retryTimer.setInterval(HelperRetryIntervalMs);
	connect(&m_retryTimer, &QTimer::timeout, this, &ScreenShare::connectHelper);

	connect(m_helper, &QLocalSocket::connected, this, [this]() {
		m_connectAttempts = 0;
		const QList< QJsonObject > queued = m_helperQueue;
		m_helperQueue.clear();
		for (const QJsonObject &cmd : queued)
			sendToHelper(cmd);
	});
	connect(m_helper, &QLocalSocket::readyRead, this, &ScreenShare::onHelperReadyRead);
	connect(m_helper, &QLocalSocket::disconnected, this, [this]() {
		m_helperBuffer.clear();
		m_helperLaunched = false;
		// share-helper quit (window closed, crash): nothing is being shared or watched any more.
		if (m_phase == Phase::Active)
			stop(false);
	});
	connect(m_helper, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
		if (m_helper->state() != QLocalSocket::ConnectedState)
			onHelperConnectFailed();
	});

	QDesktopServices::setUrlHandler(LinkScheme, this, "openLink");
	updateActions();
}

ScreenShare::~ScreenShare() {
	QDesktopServices::unsetUrlHandler(LinkScheme);
	// Don't leave share-helper running after Mumble exits (and when Mumble runs from an
	// AppImage, the helper's files disappear with it).
	if (m_helper->state() == QLocalSocket::ConnectedState) {
		m_helper->write(QByteArrayLiteral("{\"cmd\":\"quit\"}\n"));
		m_helper->waitForBytesWritten(500);
	}
}

// ---------------------------------------------------------------------------
// Hooks called from MainWindow / Messages.cpp
// ---------------------------------------------------------------------------

void ScreenShare::handleWelcomeText(const QString &html) {
	static const QRegularExpression tag(QStringLiteral("<!--\\s*mumble-share:\\s*(https://[^\\s<>\"']+)\\s*-->"));
	const QRegularExpressionMatch match = tag.match(html);
	if (!match.hasMatch())
		return;

	const QUrl url(match.captured(1));
	if (!url.isValid() || url.host().isEmpty())
		return;

	QString base = url.toString(QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::StripTrailingSlash);
	while (base.endsWith(QLatin1Char('/')))
		base.chop(1);
	if (base == m_base)
		return;

	m_base = base;
	Global::get().l->log(Log::Information, tr("Screen sharing is available on this server (%1).").arg(url.host()));
	updateActions();
}

bool ScreenShare::interceptTextMessage(const MumbleProto::TextMessage &msg) {
	// Only messages from the server itself (Ice), never from another user.
	if (msg.has_actor())
		return false;

	const QString text = u8(msg.message()).trimmed();

	if (text.startsWith(AuthPrefix)) {
		static const QRegularExpression validCode(QStringLiteral("^[A-Za-z0-9_-]{8,64}$"));
		const QString code = text.mid(AuthPrefix.size());
		if (m_phase == Phase::WaitingForCode && validCode.match(code).hasMatch()) {
			m_codeTimer.stop();
			requestToken(code);
		}
		return true; // never show sign-in codes
	}

	// The token service announces shares with a link to the browser viewer, meant for
	// stock clients. Point that link at our own viewer instead.
	if (!m_base.isEmpty() && msg.channel_id_size() > 0) {
		const QString browserLink = m_base + QStringLiteral("/watch/");
		if (text.contains(browserLink)) {
			QString rewritten = text;
			rewritten.replace(browserLink, QString(LinkScheme + QStringLiteral(":watch")));
			rewritten.replace(BrowserLabel, tr("Watch"));
			const QString server = tr("Server", "message from");
			Global::get().l->log(Log::TextMessage, tr("(Channel) %1: %2").arg(server).arg(rewritten),
								 tr("Message from %1").arg(server));
			return true;
		}
	}

	return false;
}

void ScreenShare::handleUserState(const MumbleProto::UserState &msg) {
	if (m_mode == Mode::None || Global::get().uiSession == 0 || msg.session() != Global::get().uiSession
		|| !msg.has_channel_id() || m_channel < 0)
		return;

	const qint64 newChannel = static_cast< qint64 >(msg.channel_id());
	if (newChannel == m_channel)
		return;

	// LiveKit rooms are per channel, so moving means leaving the old room.
	if (m_mode == Mode::View) {
		stop(false);
		begin(Mode::View); // share-helper swaps to the new room when the token arrives
		m_channel = newChannel;
	} else {
		stop(true);
		Global::get().l->log(Log::Information, tr("Screen sharing stopped because you changed channel."));
	}
}

void ScreenShare::serverSynchronized() {
	updateActions();
}

void ScreenShare::serverDisconnected() {
	stop(true);
	m_base.clear();
	updateActions();
}

void ScreenShare::openLink(const QUrl &url) {
	if (url.scheme() != LinkScheme)
		return;
	if (m_mode == Mode::View && m_phase == Phase::Active)
		sendToHelper(QJsonObject{ { QStringLiteral("cmd"), QStringLiteral("raise") } });
	else if (m_mode != Mode::View)
		toggle(Mode::View);
}

// ---------------------------------------------------------------------------
// Token flow
// ---------------------------------------------------------------------------

void ScreenShare::toggle(Mode mode) {
	if (m_mode == mode) {
		stop(true);
		return;
	}
	if (m_mode != Mode::None)
		stop(false); // the new page replaces the old one in share-helper
	begin(mode);
}

void ScreenShare::begin(Mode mode) {
	const unsigned int session = Global::get().uiSession;
	if (m_base.isEmpty() || session == 0) {
		updateActions();
		return;
	}

	const ClientUser *self = ClientUser::get(session);
	m_channel              = (self && self->cChannel) ? static_cast< qint64 >(self->cChannel->iId) : -1;
	m_mode                 = mode;
	m_phase                = Phase::WaitingForCode;
	const quint64 attempt  = ++m_attempt;
	updateActions();

	// The code can arrive over the Mumble connection before this HTTP reply does,
	// so the timer starts now and interceptTextMessage() takes it from there.
	m_codeTimer.start();

	QNetworkReply *reply =
		post(QStringLiteral("/api/challenge"), QJsonObject{ { QStringLiteral("session"), static_cast< qint64 >(session) } });
	connect(reply, &QNetworkReply::finished, this, [this, reply, attempt]() {
		reply->deleteLater();
		const QByteArray body = reply->readAll();
		if (attempt != m_attempt || m_phase != Phase::WaitingForCode)
			return;
		if (reply->error() != QNetworkReply::NoError)
			fail(tr("the screen-share server refused the request: %1").arg(replyError(reply, body)));
	});
}

void ScreenShare::requestToken(const QString &code) {
	const quint64 attempt = m_attempt;
	QNetworkReply *reply  = post(QStringLiteral("/api/token"),
								 QJsonObject{ { QStringLiteral("session"), static_cast< qint64 >(Global::get().uiSession) },
											  { QStringLiteral("code"), code } });
	connect(reply, &QNetworkReply::finished, this, [this, reply, attempt]() {
		reply->deleteLater();
		const QByteArray body = reply->readAll();
		if (attempt != m_attempt)
			return;
		if (reply->error() != QNetworkReply::NoError) {
			fail(tr("could not get a screen-share token: %1").arg(replyError(reply, body)));
			return;
		}
		const QJsonObject grant = QJsonDocument::fromJson(body).object();
		if (grant.value(QStringLiteral("token")).toString().isEmpty()
			|| grant.value(QStringLiteral("url")).toString().isEmpty()) {
			fail(tr("the screen-share server sent an invalid token."));
			return;
		}
		openInHelper(grant);
	});
}

void ScreenShare::openInHelper(const QJsonObject &grant) {
	m_phase = Phase::Active;
	updateActions();
	sendToHelper(QJsonObject{
		{ QStringLiteral("cmd"), QStringLiteral("open") },
		{ QStringLiteral("pageUrl"), QString(m_base + QStringLiteral("/share/")) },
		{ QStringLiteral("mode"), m_mode == Mode::Share ? QStringLiteral("share") : QStringLiteral("view") },
		{ QStringLiteral("livekitUrl"), grant.value(QStringLiteral("url")) },
		{ QStringLiteral("token"), grant.value(QStringLiteral("token")) },
	});
}

void ScreenShare::stop(bool closeHelper) {
	const bool wasActive = m_phase == Phase::Active;
	++m_attempt;
	m_codeTimer.stop();
	m_mode    = Mode::None;
	m_phase   = Phase::Idle;
	m_channel = -1;

	if (closeHelper && wasActive)
		sendToHelper(QJsonObject{ { QStringLiteral("cmd"), QStringLiteral("close") } });
	else if (!wasActive)
		m_helperQueue.clear();

	updateActions();
}

void ScreenShare::fail(const QString &message) {
	stop(false);
	Global::get().l->log(Log::Warning, tr("Screen sharing: %1").arg(message));
}

// ---------------------------------------------------------------------------
// share-helper IPC (newline-delimited JSON over QLocalSocket)
// ---------------------------------------------------------------------------

void ScreenShare::sendToHelper(const QJsonObject &cmd) {
	if (m_helper->state() == QLocalSocket::ConnectedState) {
		QByteArray line = QJsonDocument(cmd).toJson(QJsonDocument::Compact);
		line.append('\n');
		m_helper->write(line);
		m_helper->flush();
		return;
	}
	// "close" for a helper that isn't running is a no-op; don't start one for it.
	if (cmd.value(QStringLiteral("cmd")).toString() == QLatin1String("close"))
		return;
	m_helperQueue.append(cmd);
	connectHelper();
}

void ScreenShare::connectHelper() {
	if (m_helper->state() == QLocalSocket::UnconnectedState)
		m_helper->connectToServer(helperSocketName());
}

void ScreenShare::onHelperConnectFailed() {
	if (m_helperQueue.isEmpty() || m_retryTimer.isActive())
		return;

	if (!m_helperLaunched) {
		const QString program = helperProgram();
		if (program.isEmpty()
			|| !QProcess::startDetached(program, QStringList{ QStringLiteral("--background") })) {
			m_helperQueue.clear();
			fail(tr("could not start share-helper. Put it next to Mumble, in your PATH, or set "
					"MUMBLE_SHARE_HELPER to its full path."));
			return;
		}
		m_helperLaunched  = true;
		m_connectAttempts = 0;
	}

	if (++m_connectAttempts > HelperMaxConnectRetries) {
		m_helperQueue.clear();
		m_helperLaunched = false;
		fail(tr("share-helper did not start in time."));
		return;
	}
	m_retryTimer.start();
}

void ScreenShare::onHelperReadyRead() {
	m_helperBuffer += m_helper->readAll();
	if (m_helperBuffer.size() > MaxHelperLineBytes) {
		m_helperBuffer.clear();
		return;
	}
	qsizetype newline;
	while ((newline = m_helperBuffer.indexOf('\n')) >= 0) {
		const QByteArray line = m_helperBuffer.left(newline).trimmed();
		m_helperBuffer.remove(0, newline + 1);
		const QJsonObject obj = QJsonDocument::fromJson(line).object();
		const QString event   = obj.value(QStringLiteral("event")).toString();
		if (!event.isEmpty())
			onHelperEvent(event, obj.value(QStringLiteral("data")).toObject());
	}
}

void ScreenShare::onHelperEvent(const QString &event, const QJsonObject &data) {
	if (m_phase != Phase::Active)
		return;

	if (event == QLatin1String("started")) {
		Global::get().l->log(Log::Information, tr("You are sharing your screen with your channel."));
	} else if (event == QLatin1String("stopped")) {
		if (m_mode == Mode::Share) {
			stop(true);
			Global::get().l->log(Log::Information, tr("Screen sharing stopped."));
		}
	} else if (event == QLatin1String("closed")) {
		stop(false);
	} else if (event == QLatin1String("error")) {
		const QString reason  = data.value(QStringLiteral("reason")).toString();
		const QString message = data.value(QStringLiteral("message")).toString();
		if (reason == QLatin1String("share-failed")) {
			// Usually the picker was cancelled.
			stop(true);
			if (!message.isEmpty())
				Global::get().l->log(Log::Information, tr("Screen sharing cancelled (%1).").arg(message));
		} else {
			// Leave the window open: the page shows what went wrong.
			fail(message.isEmpty() ? reason : message);
		}
	}
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

void ScreenShare::updateActions() {
	const bool connected = Global::get().uiSession != 0;
	const bool available = connected && !m_base.isEmpty();

	m_shareAction->setEnabled(available);
	m_watchAction->setEnabled(available);
	m_shareAction->setChecked(m_mode == Mode::Share);
	m_watchAction->setChecked(m_mode == Mode::View);

	if (connected && !available) {
		const QString why = tr("This server doesn't support screen sharing");
		m_shareAction->setToolTip(why);
		m_watchAction->setToolTip(why);
	} else {
		m_shareAction->setToolTip(m_mode == Mode::Share ? tr("Stop sharing your screen")
														: tr("Share your screen with your channel"));
		m_watchAction->setToolTip(m_mode == Mode::View ? tr("Close the screen viewer")
													   : tr("Watch screens shared in your channel"));
	}
}

QNetworkReply *ScreenShare::post(const QString &path, const QJsonObject &body) {
	QNetworkRequest request(QUrl(QString(m_base + path)));
	request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
	request.setTransferTimeout(HttpTimeoutMs);
	return m_net->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
}

QString ScreenShare::replyError(QNetworkReply *reply, const QByteArray &body) {
	const QString detail = QJsonDocument::fromJson(body).object().value(QStringLiteral("detail")).toString();
	return detail.isEmpty() ? reply->errorString() : detail;
}

QString ScreenShare::helperSocketName() {
	// Must match share-helper's main.cpp.
	QString user = qEnvironmentVariable("USER");
	if (user.isEmpty())
		user = qEnvironmentVariable("USERNAME");
	return QStringLiteral("mumble-share-helper-") + user;
}

QString ScreenShare::helperProgram() {
	const QString fromEnv = qEnvironmentVariable("MUMBLE_SHARE_HELPER");
	if (!fromEnv.isEmpty())
		return fromEnv;

#ifdef Q_OS_WIN
	const QString exe = QStringLiteral("share-helper.exe");
#else
	const QString exe = QStringLiteral("share-helper");
#endif
	const QDir appDir(QCoreApplication::applicationDirPath());
	const QStringList candidates = { appDir.filePath(exe), appDir.filePath(QStringLiteral("share-helper/") + exe) };
	for (const QString &candidate : candidates) {
		if (QFileInfo(candidate).isExecutable())
			return candidate;
	}
	return QStandardPaths::findExecutable(QStringLiteral("share-helper"));
}
