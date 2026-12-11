// share-helper: screen-share window for the forked Mumble client.
//
// The Mumble client is a static Qt build (the only Windows build upstream supports),
// and QtWebEngine can't be linked statically. So screen sharing runs here, in a
// separate shared-Qt process, controlled over a local socket (see IpcServer).
//
//   share-helper --test          built-in getDisplayMedia() test page (Phase 0 spike)
//   share-helper --url <https>   load any page, e.g. https://DOMAIN/share/#...
//   share-helper                 wait for commands from the Mumble client

#include "AppSchemeHandler.h"
#include "HelperWindow.h"
#include "IpcServer.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QWebEngineUrlScheme>

static QString ipcName() {
    QString user = qEnvironmentVariable("USER");
    if (user.isEmpty())
        user = qEnvironmentVariable("USERNAME");
    return QStringLiteral("mumble-share-helper-") + user;
}

// If a helper is already running, hand it our request and let this process exit.
static bool forwardToRunningInstance(const QJsonObject &cmd) {
    QLocalSocket socket;
    socket.connectToServer(ipcName());
    if (!socket.waitForConnected(300))
        return false;
    socket.write(QJsonDocument(cmd).toJson(QJsonDocument::Compact) + '\n');
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
}

int main(int argc, char *argv[]) {
    // Wayland: Chromium captures the screen through the PipeWire portal.
    if (qEnvironmentVariable("XDG_SESSION_TYPE") == QLatin1String("wayland")
        && !qEnvironmentVariableIsSet("QTWEBENGINE_CHROMIUM_FLAGS")) {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--enable-features=WebRTCPipeWireCapturer");
    }

#ifdef Q_OS_LINUX
    // Ubuntu 23.10+ (AppArmor) blocks unprivileged user namespaces for apps without a
    // profile, so Chromium's sandbox can't start from an AppImage or tarball. The helper
    // only loads its own pages and the Mumble server's share page (navigation is locked
    // to that origin), so fall back to no sandbox there instead of crashing.
    if (!qEnvironmentVariableIsSet("QTWEBENGINE_DISABLE_SANDBOX")) {
        QFile restrict(QStringLiteral("/proc/sys/kernel/apparmor_restrict_unprivileged_userns"));
        if (restrict.open(QIODevice::ReadOnly) && restrict.readAll().trimmed() == "1")
            qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
    }
#endif

    // Must happen before QApplication: the built-in pages are served from a secure
    // custom scheme so getDisplayMedia() is allowed (it needs a secure context).
    AppSchemeHandler::registerScheme();

    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("share-helper"));
    QApplication::setApplicationVersion(QStringLiteral(SHARE_HELPER_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Screen-share window for the Mumble screenshare fork"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption testOpt(QStringLiteral("test"), QStringLiteral("Open the built-in screen-capture test page."));
    QCommandLineOption urlOpt(QStringLiteral("url"), QStringLiteral("Open this https page."), QStringLiteral("url"));
    QCommandLineOption noIpcOpt(QStringLiteral("no-ipc"), QStringLiteral("Don't listen for commands from Mumble."));
    QCommandLineOption backgroundOpt(QStringLiteral("background"),
                                     QStringLiteral("Start hidden and wait for commands (used by Mumble)."));
    parser.addOptions({ testOpt, urlOpt, noIpcOpt, backgroundOpt });
    parser.process(app);

    QJsonObject startCmd;
    if (parser.isSet(testOpt))
        startCmd = { { "cmd", "test" } };
    else if (parser.isSet(urlOpt))
        startCmd = { { "cmd", "openUrl" }, { "url", parser.value(urlOpt) } };
    else
        startCmd = { { "cmd", "raise" } };

    const bool background = parser.isSet(backgroundOpt);
    const bool useIpc     = !parser.isSet(noIpcOpt) || background;
    if (useIpc && forwardToRunningInstance(background ? QJsonObject{ { "cmd", "ping" } } : startCmd))
        return 0;

    HelperWindow window;
    IpcServer ipc(ipcName());
    if (useIpc) {
        if (!ipc.listen())
            qWarning("share-helper: could not listen on %s", qPrintable(ipcName()));
        QObject::connect(&ipc, &IpcServer::command, &window, &HelperWindow::handleCommand);
        QObject::connect(&window, &HelperWindow::pageEvent, &ipc, &IpcServer::broadcast);
    }

    // Started by Mumble: stay hidden until it sends "open". Closing the window later quits.
    if (background)
        return app.exec();

    // First instance with no arguments: show the home page instead of a blank window.
    if (startCmd.value(QStringLiteral("cmd")).toString() == QLatin1String("raise"))
        startCmd = { { "cmd", "home" } };
    window.handleCommand(startCmd);

    return app.exec();
}
