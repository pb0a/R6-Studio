#pragma once

#include <QObject>
#include <QString>

class QTcpServer;
class QTcpSocket;
class QTimer;

namespace r6::online {

/// RFC 8252 loopback redirect receiver: listens on 127.0.0.1 (random port) for exactly one
/// "GET /callback?code=...&state=..." from the browser, answers with a small static page and
/// stops. Requests with the wrong state are refused and ignored (they are not ours).
class LoopbackReceiver : public QObject
{
    Q_OBJECT
public:
    explicit LoopbackReceiver(QString expectedState, QObject *parent = nullptr);
    ~LoopbackReceiver() override;

    /// Starts listening. Returns the port, or 0 if no port could be opened.
    quint16 start(int timeoutMs = 5 * 60 * 1000);
    void stop();

    /// Parses an HTTP request head. Exposed for tests.
    struct Request
    {
        bool valid = false;
        QString path;
        QString code;
        QString state;
        QString error;
    };
    static Request parse(const QByteArray &head);

Q_SIGNALS:
    void received(const QString &code);
    /// "access_denied", "banned", "discord_failed", "timeout", ...
    void failed(const QString &error);

private:
    void onConnection();
    void handle(QTcpSocket *socket);
    static void reply(QTcpSocket *socket, int status, const QString &title, const QString &message);

    QString m_state;
    QTcpServer *m_server;
    QTimer *m_timeout;
    bool m_done = false;
};

} // namespace r6::online
