#pragma once

#include <QJsonObject>
#include <QMainWindow>
#include <QUrl>

class QWebChannel;
class QWebEngineDesktopMediaRequest;
class QWebEnginePage;
class QWebEnginePermission;
class QWebEngineProfile;
class QWebEngineView;
class AppSchemeHandler;

// Object exposed to the page as window.shareBridge (through QWebChannel).
class Bridge : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE void notify(const QString &type, const QString &json);
signals:
    void pageEvent(const QString &type, const QJsonObject &data);
};

class HelperWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit HelperWindow(QWidget *parent = nullptr);
    ~HelperWindow() override;

public slots:
    // Commands (from the CLI or from Mumble over IPC), one JSON object each:
    //   {"cmd":"test"}   {"cmd":"home"}
    //   {"cmd":"openUrl","url":"https://..."}
    //   {"cmd":"open","pageUrl":"https://DOMAIN/share/","mode":"share|view",
    //    "livekitUrl":"wss://lk.DOMAIN","token":"<jwt>"}
    //   {"cmd":"close"}   {"cmd":"raise"}
    void handleCommand(const QJsonObject &cmd);

signals:
    void pageEvent(const QString &type, const QJsonObject &data);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void load(const QUrl &url);
    void injectBridge();
    void onPermission(QWebEnginePermission permission);
    void onDesktopMedia(const QWebEngineDesktopMediaRequest &request);
    void onBridgeEvent(const QString &type, const QJsonObject &data);

    QWebEngineProfile *m_profile = nullptr;
    QWebEnginePage *m_page = nullptr;
    QWebEngineView *m_view = nullptr;
    QWebChannel *m_channel = nullptr;
    Bridge *m_bridge = nullptr;
    AppSchemeHandler *m_scheme = nullptr;
    QUrl m_allowedOrigin;
};
