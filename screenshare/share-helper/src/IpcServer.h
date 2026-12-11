#pragma once

#include <QHash>
#include <QJsonObject>
#include <QLocalServer>
#include <QObject>

class QLocalSocket;

// Local socket the Mumble client talks to. Newline-delimited JSON both ways:
//   Mumble -> helper:  {"cmd": "...", ...}             (see HelperWindow::handleCommand)
//   helper -> Mumble:  {"event": "started", "data": {...}}
// Access is limited to the current OS user.
class IpcServer : public QObject {
    Q_OBJECT
public:
    explicit IpcServer(const QString &name, QObject *parent = nullptr);
    bool listen();

public slots:
    void broadcast(const QString &type, const QJsonObject &data);

signals:
    void command(const QJsonObject &cmd);

private:
    void onNewConnection();
    void onReadyRead(QLocalSocket *socket);

    QString m_name;
    QLocalServer m_server;
    QHash<QLocalSocket *, QByteArray> m_buffers;
};
