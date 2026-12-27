#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QLockFile;

namespace r6::online {

class LoopbackReceiver;
class CredentialStore;

struct OnlineUser
{
    QString id;
    QString handle;
    QString displayName;
    QString role;
    bool isEmpty() const { return id.isEmpty(); }
    static OnlineUser fromJson(const QJsonObject &o);
    QJsonObject toJson() const;
};

struct ApiResult
{
    int status = 0;            ///< HTTP status, 0 when the server could not be reached
    QJsonObject json;          ///< parsed body (empty if it was not JSON)
    QString code;              ///< error code from {"error":{"code":...}}
    QString message;           ///< user-facing message
    bool ok() const { return status >= 200 && status < 300; }
};

/// The desktop app's connection to the R6 STUDIO platform: sign-in (OAuth 2.0 authorization code
/// + PKCE through the system browser and a loopback redirect, RFC 8252), token refresh, and API
/// requests. Nothing here runs unless the user opens the Community tab or has signed in before;
/// the rest of R6 STUDIO never needs a connection.
///
/// Secrets: no client secret exists (public client). The refresh token is kept in Windows
/// Credential Manager; the 15-minute access token only in memory.
class OnlineSession : public QObject
{
    Q_OBJECT
public:
    enum class State { SignedOut, SigningIn, SignedIn };
    enum class Auth { None, Optional, Required };
    using Callback = std::function<void(const ApiResult &)>;

    /// `lockDir`: folder for a lock file that stops two R6 STUDIO windows from refreshing the
    /// same token at the same moment (that would look like token theft and sign both out).
    explicit OnlineSession(QString lockDir, QObject *parent = nullptr);
    ~OnlineSession() override;

    /// Sets the server ("https://api.example.com"). Loads a remembered sign-in for that server.
    bool setServer(const QString &origin, QString *error = nullptr);
    QUrl server() const { return m_server; }
    bool hasServer() const { return m_server.isValid() && !m_server.isEmpty(); }

    State state() const { return m_state; }
    bool signedIn() const { return m_state == State::SignedIn; }
    OnlineUser user() const { return m_user; }

    void signIn();
    void cancelSignIn();
    void signOut();
    /// The address shown to the user if the browser could not be opened automatically.
    QUrl pendingSignInUrl() const { return m_pendingUrl; }
    /// Tests replace how the browser is opened.
    void setUrlOpener(std::function<bool(const QUrl &)> opener) { m_openUrl = std::move(opener); }

    void request(const QByteArray &verb, const QString &path, const QJsonObject &body, Auth auth, Callback cb, QObject *context);
    void get(const QString &path, Auth auth, Callback cb, QObject *context) { request("GET", path, {}, auth, std::move(cb), context); }

    /// A plain GET without sign-in to an address other than server() (the update server).
    void getUrl(const QUrl &url, Callback cb, QObject *context);
    /// Like getUrl(), with a verb, a JSON body and extra headers (the open community server).
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    void requestUrl(const QByteArray &verb, const QUrl &url, const QJsonObject &body, const Headers &headers, Callback cb, QObject *context);

    QString userAgent() const;
    /// For large downloads (updates) that do not go through request().
    QNetworkAccessManager *network() const { return m_nam; }
    /// Tests keep their sign-ins apart from the real one.
    void setCredentialNamespace(const QString &ns) { m_credNamespace = ns; }
    /// Drops the in-memory access token so the next request refreshes it (tests, diagnostics).
    void forgetAccessToken() { m_accessToken.clear(); }

Q_SIGNALS:
    void stateChanged();
    void signInFailed(const QString &message);
    /// The server no longer accepts this sign-in (signed out elsewhere, suspended, expired).
    void signedOutRemotely(const QString &message);

private:
    struct Pending;
    void send(const std::shared_ptr<Pending> &p, bool withToken);
    void finished(const std::shared_ptr<Pending> &p, QNetworkReply *reply, bool withToken);
    void ensureAccess(std::function<void(bool ok, const QString &error)> done);
    void runRefresh();
    void finishRefresh(bool ok, const QString &error);
    void exchangeCode(const QString &code);
    void setState(State s);
    void dropSignIn(const QString &remoteMessage = QString());
    bool storeCredential(const QString &refreshToken, const OnlineUser &user, QString *error);
    void applyTokens(const QJsonObject &json);
    static ApiResult toResult(QNetworkReply *reply, const QByteArray &body);
    CredentialStore credentials() const;

    QString m_credNamespace = QStringLiteral("R6 STUDIO/online");

    QString m_lockDir;
    QUrl m_server;
    State m_state = State::SignedOut;
    OnlineUser m_user;
    QString m_accessToken;
    QDateTime m_accessExpiry;
    QNetworkAccessManager *m_nam;

    // sign-in in progress
    QPointer<LoopbackReceiver> m_receiver;
    QString m_verifier;
    QUrl m_pendingUrl;
    std::function<bool(const QUrl &)> m_openUrl;

    // refresh in progress (single flight)
    bool m_refreshing = false;
    std::unique_ptr<QLockFile> m_lock;
    QList<std::function<void(bool, const QString &)>> m_waiters;
};

} // namespace r6::online
