#include "core/online/OnlineSession.h"

#include "core/online/CredentialStore.h"
#include "core/online/LoopbackReceiver.h"
#include "core/online/OnlineFormat.h"

#include <QDesktopServices>
#include <QDir>
#include <QJsonDocument>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>

namespace r6::online {

namespace {
constexpr qint64 kMaxResponseBytes = 4 * 1024 * 1024;
constexpr int kTimeoutMs = 20000;
const char kDeviceName[] = "R6 STUDIO for Windows"; // generic on purpose: no PC or user names

/// The API uses bearer tokens, never cookies: refuse to store any.
class NoCookies : public QNetworkCookieJar
{
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
};

QString signInError(const QString &code)
{
    if (code == QLatin1String("access_denied"))
        return QStringLiteral("Sign-in was cancelled.");
    if (code == QLatin1String("banned"))
        return QStringLiteral("This account is suspended.");
    if (code == QLatin1String("discord_failed"))
        return QStringLiteral("Discord could not complete the sign-in. Try again.");
    if (code == QLatin1String("timeout"))
        return QStringLiteral("The sign-in took too long and was stopped. Try again.");
    return QStringLiteral("Sign-in did not complete (%1). Try again.").arg(code.left(40));
}
} // namespace

struct OnlineSession::Pending
{
    QByteArray verb;
    QString path;
    QUrl url; ///< full address, used instead of server + path when set
    QJsonObject body;
    Headers headers;
    Auth auth = Auth::None;
    Callback cb;
    QPointer<QObject> context;
    bool hasContext = false;
    bool retried = false;
};

OnlineUser OnlineUser::fromJson(const QJsonObject &o)
{
    OnlineUser u;
    u.id = o.value(QStringLiteral("id")).toString().left(64);
    u.handle = o.value(QStringLiteral("handle")).toString().left(40);
    u.displayName = o.value(QStringLiteral("displayName")).toString().left(40);
    u.role = o.value(QStringLiteral("role")).toString().left(20);
    return u;
}

QJsonObject OnlineUser::toJson() const
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("handle"), handle}, {QStringLiteral("displayName"), displayName}, {QStringLiteral("role"), role}};
}

OnlineSession::OnlineSession(QString lockDir, QObject *parent) : QObject(parent), m_lockDir(std::move(lockDir)), m_nam(new QNetworkAccessManager(this))
{
    m_nam->setCookieJar(new NoCookies(m_nam));
    m_nam->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    m_nam->setTransferTimeout(kTimeoutMs);
}

OnlineSession::~OnlineSession() = default;

CredentialStore OnlineSession::credentials() const { return CredentialStore(CredentialStore::targetFor(m_server.toString(), m_credNamespace)); }

QString OnlineSession::userAgent() const { return QStringLiteral("R6STUDIO-Desktop/%1 (Windows)").arg(QStringLiteral(R6_VERSION)); }

bool OnlineSession::setServer(const QString &origin, QString *error)
{
    QUrl next;
    if (!origin.trimmed().isEmpty()) {
        const auto u = normalizeServerUrl(origin, error);
        if (!u)
            return false;
        next = *u;
    }
    if (next == m_server)
        return true;
    cancelSignIn();
    m_server = next;
    m_accessToken.clear();
    m_user = {};
    State s = State::SignedOut;
    if (hasServer()) {
        if (const auto blob = credentials().read()) {
            const QJsonObject o = QJsonDocument::fromJson(*blob).object();
            if (!o.value(QStringLiteral("refresh")).toString().isEmpty()) {
                m_user = OnlineUser::fromJson(o.value(QStringLiteral("user")).toObject());
                s = State::SignedIn; // remembered; nothing is sent until the first request
            }
        }
    }
    m_state = s;
    Q_EMIT stateChanged();
    return true;
}

void OnlineSession::setState(State s)
{
    m_state = s;
    Q_EMIT stateChanged();
}

// ----------------------------------------------------------------------------- sign-in

void OnlineSession::signIn()
{
    if (!hasServer()) {
        Q_EMIT signInFailed(QStringLiteral("Set the server address first."));
        return;
    }
    cancelSignIn();
    m_verifier = randomToken(32); // 43 characters, RFC 7636
    const QString appState = randomToken(24);
    m_receiver = new LoopbackReceiver(appState, this);
    const quint16 port = m_receiver->start();
    if (port == 0) {
        delete m_receiver;
        Q_EMIT signInFailed(QStringLiteral("Could not open a local port for the browser to return to."));
        return;
    }
    connect(m_receiver, &LoopbackReceiver::received, this, &OnlineSession::exchangeCode);
    connect(m_receiver, &LoopbackReceiver::failed, this, [this](const QString &code) {
        cancelSignIn();
        Q_EMIT signInFailed(signInError(code));
    });
    QUrl url(m_server.toString() + QStringLiteral("/v1/auth/desktop/start"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("challenge"), pkceChallenge(m_verifier));
    q.addQueryItem(QStringLiteral("port"), QString::number(port));
    q.addQueryItem(QStringLiteral("state"), appState);
    url.setQuery(q);
    m_pendingUrl = url;
    setState(State::SigningIn);
    const bool opened = m_openUrl ? m_openUrl(url) : QDesktopServices::openUrl(url);
    if (!opened)
        Q_EMIT signInFailed(QStringLiteral("Your browser could not be opened. Copy the sign-in link and open it yourself."));
}

void OnlineSession::cancelSignIn()
{
    if (m_receiver) {
        m_receiver->disconnect(this);
        m_receiver->deleteLater();
        m_receiver = nullptr;
    }
    m_verifier.clear();
    m_pendingUrl.clear();
    if (m_state == State::SigningIn)
        setState(State::SignedOut);
}

void OnlineSession::exchangeCode(const QString &code)
{
    if (m_receiver) {
        m_receiver->deleteLater();
        m_receiver = nullptr;
    }
    const QJsonObject body{{QStringLiteral("grant_type"), QStringLiteral("authorization_code")},
                           {QStringLiteral("code"), code},
                           {QStringLiteral("code_verifier"), m_verifier},
                           {QStringLiteral("device_name"), QString::fromLatin1(kDeviceName)}};
    m_verifier.clear();
    request("POST", QStringLiteral("/v1/auth/desktop/token"), body, Auth::None, [this](const ApiResult &r) {
        m_pendingUrl.clear();
        if (m_state != State::SigningIn)
            return; // cancelled meanwhile
        const QString refresh = r.json.value(QStringLiteral("refresh_token")).toString();
        if (!r.ok() || refresh.isEmpty()) {
            setState(State::SignedOut);
            Q_EMIT signInFailed(r.message.isEmpty() ? QStringLiteral("Sign-in failed.") : r.message);
            return;
        }
        const OnlineUser user = OnlineUser::fromJson(r.json.value(QStringLiteral("user")).toObject());
        QString err;
        if (!storeCredential(refresh, user, &err)) {
            // Still signed in for this session; the user will be asked again next time.
            Q_EMIT signInFailed(err + QStringLiteral(" You are signed in until R6 STUDIO closes."));
        }
        m_user = user;
        applyTokens(r.json);
        setState(State::SignedIn);
    }, this);
}

void OnlineSession::signOut()
{
    cancelSignIn();
    if (hasServer()) {
        const CredentialStore store = credentials();
        if (const auto blob = store.read()) {
            const QString refresh = QJsonDocument::fromJson(*blob).object().value(QStringLiteral("refresh")).toString();
            if (!refresh.isEmpty()) // revokes this device's token chain on the server; best effort
                request("POST", QStringLiteral("/v1/auth/desktop/revoke"), {{QStringLiteral("refresh_token"), refresh}}, Auth::None, [](const ApiResult &) {}, nullptr);
        }
        store.remove();
    }
    m_accessToken.clear();
    m_user = {};
    setState(State::SignedOut);
}

bool OnlineSession::storeCredential(const QString &refreshToken, const OnlineUser &user, QString *error)
{
    const QJsonObject o{{QStringLiteral("v"), 1}, {QStringLiteral("refresh"), refreshToken}, {QStringLiteral("user"), user.toJson()}};
    return credentials().write(QJsonDocument(o).toJson(QJsonDocument::Compact), error);
}

void OnlineSession::applyTokens(const QJsonObject &json)
{
    m_accessToken = json.value(QStringLiteral("access_token")).toString();
    const int seconds = std::clamp(json.value(QStringLiteral("expires_in")).toInt(900), 30, 3600);
    m_accessExpiry = QDateTime::currentDateTimeUtc().addSecs(seconds);
}

void OnlineSession::dropSignIn(const QString &remoteMessage)
{
    if (hasServer())
        credentials().remove();
    m_accessToken.clear();
    m_user = {};
    setState(State::SignedOut);
    if (!remoteMessage.isEmpty())
        Q_EMIT signedOutRemotely(remoteMessage);
}

// ----------------------------------------------------------------------------- tokens

void OnlineSession::ensureAccess(std::function<void(bool, const QString &)> done)
{
    if (m_state != State::SignedIn) {
        done(false, QStringLiteral("Sign in first."));
        return;
    }
    if (!m_accessToken.isEmpty() && QDateTime::currentDateTimeUtc().secsTo(m_accessExpiry) > 30) {
        done(true, {});
        return;
    }
    m_waiters.append(std::move(done));
    if (!m_refreshing)
        runRefresh();
}

void OnlineSession::runRefresh()
{
    m_refreshing = true;
    QDir().mkpath(m_lockDir);
    m_lock = std::make_unique<QLockFile>(QDir(m_lockDir).filePath(QStringLiteral("online-session.lock")));
    m_lock->setStaleLockTime(30000);
    if (!m_lock->tryLock(3000)) {
        m_lock.reset();
        finishRefresh(false, QStringLiteral("Another R6 STUDIO window is busy with the sign-in. Try again in a moment."));
        return;
    }
    // Read the token again under the lock: another R6 STUDIO window may have rotated it.
    const CredentialStore store = credentials();
    const auto blob = store.read();
    const QString refresh = blob ? QJsonDocument::fromJson(*blob).object().value(QStringLiteral("refresh")).toString() : QString();
    if (refresh.isEmpty()) {
        m_lock.reset();
        dropSignIn(QStringLiteral("You were signed out (possibly in another R6 STUDIO window)."));
        finishRefresh(false, QStringLiteral("Sign in again."));
        return;
    }
    auto p = std::make_shared<Pending>();
    p->verb = "POST";
    p->path = QStringLiteral("/v1/auth/desktop/token");
    p->body = {{QStringLiteral("grant_type"), QStringLiteral("refresh_token")}, {QStringLiteral("refresh_token"), refresh}};
    p->cb = [this](const ApiResult &r) {
        const QString next = r.json.value(QStringLiteral("refresh_token")).toString();
        if (r.ok() && !next.isEmpty()) {
            const OnlineUser user = OnlineUser::fromJson(r.json.value(QStringLiteral("user")).toObject());
            storeCredential(next, user, nullptr);
            m_lock.reset();
            applyTokens(r.json);
            if (user.handle != m_user.handle || user.displayName != m_user.displayName || user.role != m_user.role) {
                m_user = user;
                Q_EMIT stateChanged();
            }
            m_user = user;
            finishRefresh(true, {});
            return;
        }
        m_lock.reset();
        if (r.status == 400 || r.status == 401 || r.status == 403) {
            const QString msg = r.status == 403 ? r.message : QStringLiteral("Your R6 STUDIO sign-in expired or was ended on another device. Sign in again.");
            dropSignIn(msg);
            finishRefresh(false, msg);
        } else {
            finishRefresh(false, r.message);
        }
    };
    send(p, false);
}

void OnlineSession::finishRefresh(bool ok, const QString &error)
{
    m_refreshing = false;
    const auto waiters = std::move(m_waiters);
    m_waiters.clear();
    for (const auto &w : waiters)
        w(ok, error);
}

// ----------------------------------------------------------------------------- requests

void OnlineSession::request(const QByteArray &verb, const QString &path, const QJsonObject &body, Auth auth, Callback cb, QObject *context)
{
    auto p = std::make_shared<Pending>();
    p->verb = verb;
    p->path = path;
    p->body = body;
    p->auth = auth;
    p->cb = std::move(cb);
    p->context = context;
    p->hasContext = context != nullptr;
    auto fail = [p](const QString &msg, int status) {
        QTimer::singleShot(0, [p, msg, status] {
            if (p->hasContext && !p->context)
                return;
            ApiResult r;
            r.status = status;
            r.message = msg;
            p->cb(r);
        });
    };
    if (!hasServer())
        return fail(QStringLiteral("No R6 STUDIO server is set."), 0);
    if (auth == Auth::None || (auth == Auth::Optional && !signedIn()))
        return send(p, false);
    if (auth == Auth::Required && !signedIn())
        return fail(QStringLiteral("Sign in first."), 401);
    ensureAccess([this, p, fail](bool ok, const QString &err) {
        if (ok)
            send(p, true);
        else if (p->auth == Auth::Optional)
            send(p, false);
        else
            fail(err, 401);
    });
}

void OnlineSession::getUrl(const QUrl &url, Callback cb, QObject *context) { requestUrl("GET", url, {}, {}, std::move(cb), context); }

void OnlineSession::requestUrl(const QByteArray &verb, const QUrl &url, const QJsonObject &body, const Headers &headers, Callback cb, QObject *context)
{
    auto p = std::make_shared<Pending>();
    p->verb = verb;
    p->url = url;
    p->body = body;
    p->headers = headers;
    p->cb = std::move(cb);
    p->context = context;
    p->hasContext = context != nullptr;
    send(p, false);
}

void OnlineSession::send(const std::shared_ptr<Pending> &p, bool withToken)
{
    QNetworkRequest req(p->url.isEmpty() ? QUrl(m_server.toString() + p->path) : p->url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(kTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (withToken)
        req.setRawHeader("Authorization", "Bearer " + m_accessToken.toLatin1());
    for (const auto &h : p->headers)
        req.setRawHeader(h.first, h.second);
    QByteArray data;
    if (p->verb == "POST" || p->verb == "PUT" || p->verb == "PATCH") {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        data = QJsonDocument(p->body).toJson(QJsonDocument::Compact);
    }
    QNetworkReply *reply = m_nam->sendCustomRequest(req, p->verb, data);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxResponseBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, p, reply, withToken] { finished(p, reply, withToken); });
}

void OnlineSession::finished(const std::shared_ptr<Pending> &p, QNetworkReply *reply, bool withToken)
{
    const QByteArray body = reply->read(kMaxResponseBytes);
    const ApiResult r = toResult(reply, body);
    reply->deleteLater();
    if (withToken && r.status == 401 && !p->retried && signedIn()) {
        // The access token was refused (expired early, or revoked): refresh once and retry.
        p->retried = true;
        m_accessToken.clear();
        ensureAccess([this, p](bool ok, const QString &err) {
            if (ok) {
                send(p, true);
                return;
            }
            if (p->hasContext && !p->context)
                return;
            ApiResult e;
            e.status = 401;
            e.message = err;
            p->cb(e);
        });
        return;
    }
    if (p->hasContext && !p->context)
        return;
    p->cb(r);
}

ApiResult OnlineSession::toResult(QNetworkReply *reply, const QByteArray &body)
{
    ApiResult r;
    r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error == QJsonParseError::NoError && doc.isObject())
        r.json = doc.object();
    if (r.status == 0) {
        switch (reply->error()) {
        case QNetworkReply::SslHandshakeFailedError:
            r.message = QStringLiteral("The secure connection to the R6 STUDIO server could not be verified.");
            break;
        case QNetworkReply::OperationCanceledError:
            r.message = QStringLiteral("The server took too long to answer, or sent too much data.");
            break;
        default:
            r.message = QStringLiteral("Could not reach the R6 STUDIO server. Check your internet connection and try again.");
        }
        return r;
    }
    if (r.ok())
        return r;
    const QJsonObject err = r.json.value(QStringLiteral("error")).toObject();
    r.code = err.value(QStringLiteral("code")).toString().left(60);
    r.message = err.value(QStringLiteral("message")).toString().left(400);
    if (r.status == 429)
        r.message = QStringLiteral("Too many requests. Wait a moment and try again.");
    else if (r.message.isEmpty())
        r.message = QStringLiteral("The server answered with an error (HTTP %1).").arg(r.status);
    return r;
}

} // namespace r6::online
