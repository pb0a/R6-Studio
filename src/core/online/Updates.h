#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <memory>
#include <optional>

class QFile;
class QLockFile;
class QNetworkReply;
class QCryptographicHash;

namespace r6::online {

class OnlineSession;

// ----------------------------------------------------------------------------- verification (pure)

/// A release-signing public key the app trusts (ECDSA P-256, raw X||Y, 64 bytes).
struct TrustedKey
{
    QString id; ///< first 16 hex characters of SHA-256(X||Y), as printed by r6sign
    QByteArray xy;
};

/// Parses "base64,base64" (the R6_UPDATE_PUBLIC_KEYS build setting; commas, semicolons or spaces).
QList<TrustedKey> parseTrustedKeys(const QString &list);
/// The keys this build was made with. Empty = this build cannot install updates.
QList<TrustedKey> builtInUpdateKeys();
QString keyIdFor(const QByteArray &xy);
/// ECDSA P-256 / SHA-256 verification through Windows CNG. `signature` is r||s (64 bytes).
bool verifyP256(const QByteArray &xy, const QByteArray &data, const QByteArray &signature);

/// -1, 0, 1; nullopt if either is not "major.minor.patch".
std::optional<int> compareVersions(const QString &a, const QString &b);

/// One published version of the app.
struct Release
{
    QString version; ///< internal number; always rises, never shown to people
    QString shown;   ///< what people see ("1.0"); several releases may share it
    QString notes;
    QDateTime issued;
    QUrl url;
    qint64 size = 0;
    QByteArray sha256; ///< lowercase hex
};

/// The newest release, plus the earlier ones people can go back to. All of it is signed.
struct UpdateManifest : Release
{
    QString channel;
    QDateTime expires;
    QString fileName;
    QList<Release> history; ///< newest first, without the release itself
};

/// Checks the envelope's signature against `keys` and parses the signed manifest. Nothing in an
/// envelope is used unless the signature is valid.
std::optional<UpdateManifest> verifyUpdate(const QByteArray &envelope, const QList<TrustedKey> &keys, QString *error);

/// Whether a verified manifest may be installed on this PC: it must be newer than the running
/// version, not expired, and not older than a manifest seen before (no replay of old releases).
/// Returns an empty string when it may be installed.
QString installBlocker(const UpdateManifest &m, const QString &currentVersion, const QDateTime &lastIssuedSeen, const QDateTime &now);

// ----------------------------------------------------------------------------- manager

/// Checks for, downloads, verifies and installs updates of the single-file R6 STUDIO.exe, and
/// handles the rollback bookkeeping with the launcher (see launcher/update_state.h).
class UpdateManager : public QObject
{
    Q_OBJECT
public:
    enum class State { Idle, Checking, UpToDate, Available, Downloading, ReadyToRestart, Error };

    UpdateManager(OnlineSession &session, QString dataDir, QObject *parent = nullptr);
    ~UpdateManager() override;

    /// The address built into this version (R6_UPDATE_URL); empty if there is none.
    static QString builtInServer();
    /// Where updates come from. Without one, the Community server is used.
    bool setServer(const QString &origin, QString *error = nullptr);
    QUrl server() const;

    /// Tests and diagnostics: trust other keys / a different launcher path.
    void setTrustedKeys(QList<TrustedKey> keys) { m_keys = std::move(keys); }
    void setLauncherPath(const QString &path) { m_launcher = path; }
    void setCurrentVersion(const QString &v) { m_current = v; }

    bool configured(QString *why = nullptr) const;
    /// The single-file launcher this app was started from (empty when run from a folder build).
    QString launcherPath() const { return m_launcher; }
    bool canInstall(QString *why = nullptr) const;

    State state() const { return m_state; }
    QString message() const { return m_message; }
    std::optional<Release> available() const { return m_available; }
    /// Everything the server has, newest first. Empty until a check worked.
    const QList<Release> &releases() const { return m_releases; }
    QString currentVersion() const { return m_current; } ///< internal number of the running app
    /// The version number people see, built in (R6_SHOWN_VERSION).
    static QString shownVersion();
    /// When the running version came out: from the server once known, else the day it was built.
    QDateTime currentIssued() const;
    int progress() const { return m_progress; } ///< 0..1000 while downloading
    QDateTime lastCheck() const { return m_lastCheck; }
    bool isSkipped(const QString &version) const { return m_skipped == version; }

    void check();
    /// Checks quietly and installs what it finds without asking, except a version that was rolled
    /// back. The new version is used from the next start. Reports through backgroundFinished().
    void updateInBackground();
    void install();
    /// Installs a release from releases(), usually an earlier one. The caller also has to turn
    /// automatic updates off, or the app would update itself straight back.
    void installRelease(const QString &version);
    /// Starts the new version and returns true; the caller then quits the app.
    bool restart();

    /// Manual rollback to the version kept as "<launcher>.previous".
    QString previousVersion() const;
    bool rollBack(QString *error);

    /// Call once the app has run normally for a few seconds after start. Marks an installed update
    /// as working and returns a note for the user ("Updated to ...", or why it was rolled back).
    QString confirmStartup(bool *warning);

Q_SIGNALS:
    void changed();
    /// A background update found something: `installed` = in place, waiting for a restart;
    /// otherwise it is available but this copy cannot replace itself.
    void backgroundFinished(bool installed);

private:
    void startCheck();
    /// True if R6 STUDIO.exe already is the release in `m` (another window installed it).
    bool launcherIs(const Release &r) const;
    void download();
    void setState(State s, const QString &message = QString());
    void loadMemo();
    void saveMemo() const;
    void downloadFinished();
    void abortDownload(const QString &message);

    OnlineSession &m_session;
    QString m_dataDir;
    QList<TrustedKey> m_keys;
    QString m_launcher;
    QString m_current;
    State m_state = State::Idle;
    QString m_message;
    std::optional<Release> m_available;
    QList<Release> m_releases;
    Release m_target; ///< what is being installed
    int m_progress = 0;
    QDateTime m_lastCheck;
    QDateTime m_lastIssued;
    QString m_skipped;
    QPointer<QNetworkReply> m_reply;
    QFile *m_file = nullptr;
    QCryptographicHash *m_hash = nullptr;
    qint64 m_received = 0;
    QUrl m_server;
    bool m_background = false;
    std::unique_ptr<QLockFile> m_lock; ///< held while installing: only one window replaces the file
};

} // namespace r6::online
