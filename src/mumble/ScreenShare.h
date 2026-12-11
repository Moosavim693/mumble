// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_SCREENSHARE_H_
#define MUMBLE_MUMBLE_SCREENSHARE_H_

#include <QtCore/QByteArray>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QUrl>

class MainWindow;
class QAction;
class QLocalSocket;
class QNetworkAccessManager;
class QNetworkReply;
class QToolBar;

namespace MumbleProto {
class TextMessage;
class UserState;
} // namespace MumbleProto

/// Screen sharing for the mumble-share fork.
///
/// Video never goes through Murmur. The server advertises a companion web service
/// (token service + LiveKit SFU) in its welcome text as
///     <!-- mumble-share:https://voice.example.org -->
/// To share or watch, the client asks that service for a LiveKit token. The service
/// proves who we are by sending our Mumble session a private "lkauth:<code>" message
/// over Ice, which this class swallows and trades for the token. The token is then
/// handed to share-helper (a separate QtWebEngine process) over a local socket, and
/// share-helper does the actual capture and WebRTC.
class ScreenShare : public QObject {
	Q_OBJECT
	Q_DISABLE_COPY(ScreenShare)

public:
	/// Adds the "Share screen" and "Watch screens" buttons to @p toolbar, before @p before.
	ScreenShare(MainWindow *mw, QToolBar *toolbar, QAction *before);
	~ScreenShare() override;

	void handleWelcomeText(const QString &html);
	/// @returns true when the message belongs to screen sharing and must not be logged as-is.
	bool interceptTextMessage(const MumbleProto::TextMessage &msg);
	void handleUserState(const MumbleProto::UserState &msg);
	void serverSynchronized();
	void serverDisconnected();

public slots:
	/// Handler for mumble-share: links in the chat log (QDesktopServices URL handler).
	void openLink(const QUrl &url);

private:
	enum class Mode { None, Share, View };
	enum class Phase { Idle, WaitingForCode, Active };

	void toggle(Mode mode);
	void begin(Mode mode);
	void stop(bool closeHelper);
	void fail(const QString &message);
	void requestToken(const QString &code);
	void openInHelper(const QJsonObject &grant);

	void sendToHelper(const QJsonObject &cmd);
	void connectHelper();
	void onHelperConnectFailed();
	void onHelperReadyRead();
	void onHelperEvent(const QString &event, const QJsonObject &data);

	void updateActions();
	QNetworkReply *post(const QString &path, const QJsonObject &body);

	static QString helperProgram();
	static QString helperSocketName();
	static QString replyError(QNetworkReply *reply, const QByteArray &body);

	QAction *m_shareAction;
	QAction *m_watchAction;
	QNetworkAccessManager *m_net;
	QLocalSocket *m_helper;
	QByteArray m_helperBuffer;
	QList< QJsonObject > m_helperQueue;
	QTimer m_codeTimer;
	QTimer m_retryTimer;
	int m_connectAttempts = 0;
	bool m_helperLaunched = false;

	QString m_base; ///< e.g. "https://voice.example.org", no trailing slash; empty when unsupported
	Mode m_mode     = Mode::None;
	Phase m_phase   = Phase::Idle;
	qint64 m_channel = -1;
	quint64 m_attempt = 0; ///< bumped on every start/stop so stale HTTP replies are ignored
};

#endif // MUMBLE_MUMBLE_SCREENSHARE_H_
