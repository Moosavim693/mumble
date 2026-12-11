#include "IpcServer.h"

#include <QJsonDocument>
#include <QLocalSocket>

static constexpr int MaxLineBytes = 64 * 1024;

IpcServer::IpcServer(const QString &name, QObject *parent) : QObject(parent), m_name(name) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &IpcServer::onNewConnection);
}

bool IpcServer::listen() {
    // main() already tried to connect and nobody answered, so a leftover socket
    // file (Unix, after a crash) is stale and safe to remove.
    QLocalServer::removeServer(m_name);
    return m_server.listen(m_name);
}

void IpcServer::onNewConnection() {
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        m_buffers.insert(socket, {});
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
    }
}

void IpcServer::onReadyRead(QLocalSocket *socket) {
    QByteArray &buffer = m_buffers[socket];
    buffer += socket->readAll();
    if (buffer.size() > MaxLineBytes) {
        socket->disconnectFromServer();
        return;
    }
    qsizetype newline;
    while ((newline = buffer.indexOf('\n')) >= 0) {
        const QByteArray line = buffer.left(newline).trimmed();
        buffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isObject())
            emit command(doc.object());
    }
}

void IpcServer::broadcast(const QString &type, const QJsonObject &data) {
    const QByteArray line =
        QJsonDocument(QJsonObject{ { "event", type }, { "data", data } }).toJson(QJsonDocument::Compact) + '\n';
    for (auto it = m_buffers.cbegin(); it != m_buffers.cend(); ++it)
        it.key()->write(line);
}
