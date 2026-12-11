#include "HelperWindow.h"

#include <QCoreApplication>

#include "AppSchemeHandler.h"
#include "ScreenPicker.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QFile>
#include <QJsonDocument>
#include <QUrlQuery>
#include <QWebChannel>
#include <QWebEngineDesktopMediaRequest>
#include <QWebEnginePage>
#include <QWebEnginePermission>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineView>

namespace {

const QUrl TestPage(QStringLiteral("sharehelper://app/capture-test.html"));
const QUrl HomePage(QStringLiteral("sharehelper://app/home.html"));

bool sameOrigin(const QUrl &a, const QUrl &b) {
    return a.scheme() == b.scheme() && a.host() == b.host() && a.port(-1) == b.port(-1);
}

// Only the allowed origin may load in the main frame; anything else opens in the
// system browser. This keeps window.shareBridge away from arbitrary pages.
class SharePage : public QWebEnginePage {
public:
    SharePage(QWebEngineProfile *profile, const QUrl *allowed, QObject *parent)
        : QWebEnginePage(profile, parent), m_allowed(allowed) {}

protected:
    bool acceptNavigationRequest(const QUrl &url, NavigationType, bool isMainFrame) override {
        if (!isMainFrame || url.scheme() == QLatin1String("about") || url.scheme() == QLatin1String("data"))
            return true;
        if (sameOrigin(url, *m_allowed))
            return true;
        QDesktopServices::openUrl(url);
        return false;
    }
    QWebEnginePage *createWindow(WebWindowType) override { return nullptr; }

private:
    const QUrl *m_allowed;
};

} // namespace

void Bridge::notify(const QString &type, const QString &json) {
    emit pageEvent(type, QJsonDocument::fromJson(json.toUtf8()).object());
}

HelperWindow::HelperWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Screen share"));
    resize(1100, 700);

    m_profile = new QWebEngineProfile(this); // off-the-record: nothing written to disk
    m_scheme = new AppSchemeHandler(this);
    m_profile->installUrlSchemeHandler(AppSchemeHandler::Scheme, m_scheme);

    m_page = new SharePage(m_profile, &m_allowedOrigin, this);
    // Off by default. Without it Qt answers every getDisplayMedia() with
    // INVALID_STATE ("AbortError: Invalid state") right after the picker.
    m_page->settings()->setAttribute(QWebEngineSettings::ScreenCaptureEnabled, true);
    m_view = new QWebEngineView(this);
    m_view->setPage(m_page);
    setCentralWidget(m_view);

    m_bridge = new Bridge(this);
    m_channel = new QWebChannel(this);
    m_channel->registerObject(QStringLiteral("bridge"), m_bridge);
    m_page->setWebChannel(m_channel);
    injectBridge();

    connect(m_bridge, &Bridge::pageEvent, this, &HelperWindow::onBridgeEvent);
    connect(m_page, &QWebEnginePage::permissionRequested, this, &HelperWindow::onPermission);
    connect(m_page, &QWebEnginePage::desktopMediaRequested, this, &HelperWindow::onDesktopMedia);
}

HelperWindow::~HelperWindow() {
    // The page must go before its profile, or QtWebEngine warns and may crash.
    delete m_view;
    delete m_page;
    m_view = nullptr;
    m_page = nullptr;
}

void HelperWindow::injectBridge() {
    QFile lib(QStringLiteral(":/qtwebchannel/qwebchannel.js"));
    if (!lib.open(QIODevice::ReadOnly)) {
        qWarning("share-helper: qwebchannel.js not found in resources");
        return;
    }
    QString source = QString::fromUtf8(lib.readAll());
    source += QStringLiteral(R"JS(
;(function () {
  if (typeof qt === "undefined" || !qt.webChannelTransport) return;
  new QWebChannel(qt.webChannelTransport, function (channel) {
    window.shareBridge = channel.objects.bridge;
    window.dispatchEvent(new Event("sharebridgeready"));
  });
})();
)JS");

    QWebEngineScript script;
    script.setName(QStringLiteral("shareBridge"));
    script.setSourceCode(source);
    script.setInjectionPoint(QWebEngineScript::DocumentCreation);
    script.setWorldId(QWebEngineScript::MainWorld);
    script.setRunsOnSubFrames(false);
    m_page->scripts().insert(script);
}

void HelperWindow::load(const QUrl &url) {
    m_allowedOrigin = url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment);
    m_view->load(url);
    show();
    raise();
    activateWindow();
}

void HelperWindow::handleCommand(const QJsonObject &cmd) {
    const QString name = cmd.value(QStringLiteral("cmd")).toString();

    if (name == QLatin1String("test")) {
        load(TestPage);
    } else if (name == QLatin1String("home")) {
        load(HomePage);
    } else if (name == QLatin1String("openUrl")) {
        const QUrl url(cmd.value(QStringLiteral("url")).toString());
        if (url.scheme() != QLatin1String("https")) {
            emit pageEvent(QStringLiteral("error"), { { "reason", "only https URLs are allowed" } });
            return;
        }
        load(url);
    } else if (name == QLatin1String("open")) {
        QUrl page(cmd.value(QStringLiteral("pageUrl")).toString());
        if (page.scheme() != QLatin1String("https")) {
            emit pageEvent(QStringLiteral("error"), { { "reason", "pageUrl must be https" } });
            return;
        }
        QUrlQuery fragment;
        fragment.addQueryItem(QStringLiteral("mode"), cmd.value(QStringLiteral("mode")).toString(QStringLiteral("view")));
        fragment.addQueryItem(QStringLiteral("url"), cmd.value(QStringLiteral("livekitUrl")).toString());
        fragment.addQueryItem(QStringLiteral("token"), cmd.value(QStringLiteral("token")).toString());
        page.setFragment(fragment.toString(QUrl::FullyEncoded), QUrl::StrictMode);
        load(page);
    } else if (name == QLatin1String("close")) {
        m_view->setUrl(QUrl(QStringLiteral("about:blank"))); // tears down capture + WebRTC
        hide();
        emit pageEvent(QStringLiteral("closed"), {});
    } else if (name == QLatin1String("quit")) {
        QCoreApplication::quit(); // Mumble is exiting
    } else if (name == QLatin1String("raise")) {
        show();
        raise();
        activateWindow();
    }
}

void HelperWindow::onPermission(QWebEnginePermission permission) {
    using T = QWebEnginePermission::PermissionType;
    const T type = permission.permissionType();
    const bool capture = type == T::DesktopVideoCapture || type == T::DesktopAudioVideoCapture;
    if (capture && sameOrigin(permission.origin(), m_allowedOrigin))
        permission.grant();
    else
        permission.deny();
}

void HelperWindow::onDesktopMedia(const QWebEngineDesktopMediaRequest &request) {
    ScreenPicker picker(request.screensModel(), request.windowsModel(), this);
    if (picker.exec() != QDialog::Accepted) {
        request.cancel();
        return;
    }
    if (picker.kind() == ScreenPicker::Kind::Screen)
        request.selectScreen(picker.index());
    else
        request.selectWindow(picker.index());
}

void HelperWindow::onBridgeEvent(const QString &type, const QJsonObject &data) {
    if (type == QLatin1String("started"))
        setWindowTitle(QStringLiteral("Screen share · sharing"));
    else if (type == QLatin1String("stopped"))
        setWindowTitle(QStringLiteral("Screen share"));
    emit pageEvent(type, data);
}

void HelperWindow::closeEvent(QCloseEvent *event) {
    m_view->setUrl(QUrl(QStringLiteral("about:blank")));
    emit pageEvent(QStringLiteral("closed"), {});
    event->accept();
}
