#include "AppSchemeHandler.h"

#include <QFile>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>

void AppSchemeHandler::registerScheme() {
    QWebEngineUrlScheme scheme(Scheme);
    scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    scheme.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::LocalScheme);
    QWebEngineUrlScheme::registerScheme(scheme);
}

void AppSchemeHandler::requestStarted(QWebEngineUrlRequestJob *job) {
    const QString path = job->requestUrl().path();
    if (path.contains(QLatin1String(".."))) {
        job->fail(QWebEngineUrlRequestJob::UrlInvalid);
        return;
    }
    auto *file = new QFile(QStringLiteral(":/pages") + path, job);
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        return;
    }
    const QByteArray mime = path.endsWith(QLatin1String(".js")) ? "text/javascript" : "text/html";
    job->reply(mime, file);
}
