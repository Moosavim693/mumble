#pragma once

#include <QWebEngineUrlSchemeHandler>

// Serves the built-in pages (qrc :/pages/...) as sharehelper://app/<file>.
// The scheme is registered as secure, so getDisplayMedia() works on those pages.
class AppSchemeHandler : public QWebEngineUrlSchemeHandler {
    Q_OBJECT
public:
    static constexpr const char *Scheme = "sharehelper";
    static void registerScheme(); // call before QApplication is created

    using QWebEngineUrlSchemeHandler::QWebEngineUrlSchemeHandler;
    void requestStarted(QWebEngineUrlRequestJob *job) override;
};
