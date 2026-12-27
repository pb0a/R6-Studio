#include "core/online/LoopbackReceiver.h"

#include <QHostAddress>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace r6::online {

namespace {
constexpr int kMaxHead = 8 * 1024;

bool sameState(const QString &a, const QString &b)
{
    if (a.size() != b.size())
        return false;
    int diff = 0; // constant time
    for (int i = 0; i < a.size(); ++i)
        diff |= a.at(i).unicode() ^ b.at(i).unicode();
    return diff == 0;
}
} // namespace

LoopbackReceiver::LoopbackReceiver(QString expectedState, QObject *parent)
    : QObject(parent), m_state(std::move(expectedState)), m_server(new QTcpServer(this)), m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        if (m_done)
            return;
        m_done = true;
        stop();
        Q_EMIT failed(QStringLiteral("timeout"));
    });
    connect(m_server, &QTcpServer::newConnection, this, &LoopbackReceiver::onConnection);
}

LoopbackReceiver::~LoopbackReceiver() { stop(); }

quint16 LoopbackReceiver::start(int timeoutMs)
{
    // Loopback only: nothing on the network can reach this listener.
    if (!m_server->listen(QHostAddress::LocalHost, 0))
        return 0;
    m_timeout->start(timeoutMs);
    return m_server->serverPort();
}

void LoopbackReceiver::stop()
{
    m_timeout->stop();
    if (m_server->isListening())
        m_server->close();
}

LoopbackReceiver::Request LoopbackReceiver::parse(const QByteArray &head)
{
    Request r;
    const int eol = head.indexOf("\r\n");
    const QList<QByteArray> parts = head.left(eol < 0 ? head.size() : eol).split(' ');
    if (parts.size() != 3 || parts[0] != "GET" || !parts[2].startsWith("HTTP/1."))
        return r;
    const QByteArray target = parts[1];
    if (!target.startsWith('/') || target.size() > 2048)
        return r;
    const int q = target.indexOf('?');
    r.path = QString::fromLatin1(target.left(q < 0 ? target.size() : q));
    if (q >= 0) {
        const QUrlQuery query(QString::fromLatin1(target.mid(q + 1)));
        r.code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
        r.state = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
        r.error = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    }
    r.valid = true;
    return r;
}

void LoopbackReceiver::onConnection()
{
    while (QTcpSocket *s = m_server->nextPendingConnection()) {
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s] { handle(s); });
        QTimer::singleShot(10000, s, [s] { s->abort(); }); // slow or idle clients
    }
}

void LoopbackReceiver::handle(QTcpSocket *socket)
{
    const QByteArray peek = socket->peek(kMaxHead + 1);
    if (!peek.contains("\r\n\r\n")) {
        if (peek.size() > kMaxHead)
            socket->abort();
        return; // wait for the rest of the head
    }
    socket->readAll();
    const Request r = parse(peek);
    if (!r.valid || r.path != QLatin1String("/callback")) {
        reply(socket, 404, QStringLiteral("Not found"), QStringLiteral("Nothing here."));
        return;
    }
    if (m_done || !sameState(r.state, m_state)) {
        reply(socket, 400, QStringLiteral("Sign-in not recognised"),
              QStringLiteral("This sign-in was not started by this R6 STUDIO window, or it already finished. Start the sign-in again from R6 STUDIO."));
        return;
    }
    m_done = true;
    stop();
    if (!r.error.isEmpty() || r.code.isEmpty()) {
        const QString err = r.error.isEmpty() ? QStringLiteral("no_code") : r.error.left(40);
        reply(socket, 200, QStringLiteral("Sign-in cancelled"), QStringLiteral("You can close this tab and return to R6 STUDIO."));
        Q_EMIT failed(err);
        return;
    }
    reply(socket, 200, QStringLiteral("Signed in"), QStringLiteral("You can close this tab and return to R6 STUDIO."));
    Q_EMIT received(r.code.left(200));
}

void LoopbackReceiver::reply(QTcpSocket *socket, int status, const QString &title, const QString &message)
{
    // Static text only (the arguments are our own strings), no scripts or external resources.
    const QByteArray body = QStringLiteral(
                                "<!doctype html><html><head><meta charset=\"utf-8\"><title>R6 STUDIO - %1</title>"
                                "<style>body{font:16px system-ui,sans-serif;background:#0b0f17;color:#e6e9ef;display:grid;place-items:center;height:100vh;margin:0}"
                                "main{text-align:center}h1{font-size:22px;letter-spacing:.5px}p{color:#9aa4b2}</style></head>"
                                "<body><main><h1>%1</h1><p>%2</p></main></body></html>")
                                .arg(title, message)
                                .toUtf8();
    const char *reason = status == 200 ? "OK" : status == 400 ? "Bad Request" : "Not Found";
    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\n"
                      "Content-Type: text/html; charset=utf-8\r\n"
                      "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
                      "Cache-Control: no-store\r\n"
                      "Referrer-Policy: no-referrer\r\n"
                      "Connection: close\r\n"
                      "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
    socket->write(head + body);
    socket->disconnectFromHost();
}

} // namespace r6::online
