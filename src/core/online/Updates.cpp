#include "core/online/Updates.h"

#include "core/online/OnlineFormat.h"
#include "core/online/OnlineSession.h"
#include "core/utilities/FileUtil.h"

#include "update_state.h" // launcher/update_state.h: bookkeeping shared with the launcher

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryFile>

#include <algorithm>
#include <windows.h>
#include <bcrypt.h>

namespace r6::online {

namespace {
constexpr qint64 kMaxPackage = 300LL * 1024 * 1024;
const char kChannel[] = "stable";

QString wq(const std::wstring &w) { return QString::fromStdWString(w); }
std::wstring qw(const QString &s) { return s.toStdWString(); }
} // namespace

// ----------------------------------------------------------------------------- verification

QString keyIdFor(const QByteArray &xy) { return QString::fromLatin1(QCryptographicHash::hash(xy, QCryptographicHash::Sha256).toHex().left(16)); }

QList<TrustedKey> parseTrustedKeys(const QString &list)
{
    QList<TrustedKey> out;
    for (const QString &part : list.split(QRegularExpression(QStringLiteral("[;,\\s]+")), Qt::SkipEmptyParts)) {
        const auto dec = QByteArray::fromBase64Encoding(part.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (dec && dec.decoded.size() == 64)
            out.append({keyIdFor(dec.decoded), dec.decoded});
    }
    return out;
}

QList<TrustedKey> builtInUpdateKeys() { return parseTrustedKeys(QStringLiteral(R6_UPDATE_PUBLIC_KEYS)); }

bool verifyP256(const QByteArray &xy, const QByteArray &data, const QByteArray &signature)
{
    if (xy.size() != 64 || signature.size() != 64)
        return false;
    const QByteArray digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0)
        return false;
    QByteArray blob(int(sizeof(BCRYPT_ECCKEY_BLOB)), '\0');
    auto *hdr = reinterpret_cast<BCRYPT_ECCKEY_BLOB *>(blob.data());
    hdr->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    hdr->cbKey = 32;
    blob += xy;
    BCRYPT_KEY_HANDLE key = nullptr;
    const bool ok = BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), 0) == 0 &&
                    BCryptVerifySignature(key, nullptr, reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())), ULONG(digest.size()),
                                          reinterpret_cast<PUCHAR>(const_cast<char *>(signature.constData())), ULONG(signature.size()), 0) == 0;
    if (key)
        BCryptDestroyKey(key);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

std::optional<int> compareVersions(const QString &a, const QString &b)
{
    static const QRegularExpression re(QStringLiteral("^(\\d{1,5})\\.(\\d{1,5})\\.(\\d{1,5})$"));
    const auto ma = re.match(a), mb = re.match(b);
    if (!ma.hasMatch() || !mb.hasMatch())
        return std::nullopt;
    for (int i = 1; i <= 3; ++i) {
        const int x = ma.captured(i).toInt(), y = mb.captured(i).toInt();
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}

namespace {
Release readRelease(const QJsonObject &o)
{
    const QJsonObject pkg = o.value(QStringLiteral("package")).toObject();
    Release r;
    r.version = o.value(QStringLiteral("version")).toString();
    r.shown = o.value(QStringLiteral("shown")).toString().left(20);
    if (r.shown.isEmpty())
        r.shown = r.version; // published before versions had a shown number
    r.notes = o.value(QStringLiteral("notes")).toString().left(4000);
    r.issued = QDateTime::fromString(o.value(QStringLiteral("issued")).toString(), Qt::ISODate);
    r.url = QUrl(pkg.value(QStringLiteral("url")).toString(), QUrl::StrictMode);
    r.size = static_cast<qint64>(pkg.value(QStringLiteral("size")).toDouble());
    r.sha256 = pkg.value(QStringLiteral("sha256")).toString().toLatin1();
    return r;
}

bool releaseValid(const Release &r)
{
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    return compareVersions(r.version, r.version) && r.issued.isValid() && r.size > 0 && r.size <= kMaxPackage &&
           hex64.match(QString::fromLatin1(r.sha256)).hasMatch() && isAllowedWebUrl(r.url);
}
} // namespace

std::optional<UpdateManifest> verifyUpdate(const QByteArray &envelope, const QList<TrustedKey> &keys, QString *error)
{
    auto fail = [error](const QString &m) {
        if (error)
            *error = m;
        return std::nullopt;
    };
    if (envelope.size() > 64 * 1024)
        return fail(QStringLiteral("The update information is too large."));
    const QJsonObject env = QJsonDocument::fromJson(envelope).object();
    if (env.value(QStringLiteral("format")).toString() != QLatin1String("r6studio-signed-update"))
        return fail(QStringLiteral("The server did not send update information."));
    const auto manifestB64 = QByteArray::fromBase64Encoding(env.value(QStringLiteral("manifest")).toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto sigB64 = QByteArray::fromBase64Encoding(env.value(QStringLiteral("signature")).toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!manifestB64 || !sigB64 || manifestB64.decoded.isEmpty() || manifestB64.decoded.size() > 32 * 1024)
        return fail(QStringLiteral("The update information is damaged."));
    const QString keyId = env.value(QStringLiteral("keyId")).toString();
    const TrustedKey *key = nullptr;
    for (const TrustedKey &k : keys)
        if (k.id == keyId)
            key = &k;
    if (!key)
        return fail(QStringLiteral("The update is signed with a key this version of R6 STUDIO does not trust. It was not installed."));
    if (!verifyP256(key->xy, manifestB64.decoded, sigB64.decoded))
        return fail(QStringLiteral("The update's signature is not valid. It may have been tampered with and was not installed."));

    // Signed by a trusted key: now read it (still checking every field).
    const QJsonObject o = QJsonDocument::fromJson(manifestB64.decoded).object();
    UpdateManifest m;
    static_cast<Release &>(m) = readRelease(o);
    m.channel = o.value(QStringLiteral("channel")).toString();
    m.expires = QDateTime::fromString(o.value(QStringLiteral("expires")).toString(), Qt::ISODate);
    m.fileName = o.value(QStringLiteral("package")).toObject().value(QStringLiteral("fileName")).toString().left(100);
    if (o.value(QStringLiteral("format")).toString() != QLatin1String("r6studio-update") || !m.expires.isValid() || !releaseValid(m))
        return fail(QStringLiteral("The update information is incomplete."));
    for (const QJsonValue &v : o.value(QStringLiteral("history")).toArray()) {
        const Release r = readRelease(v.toObject());
        if (releaseValid(r) && compareVersions(r.version, m.version) == -1)
            m.history.append(r);
    }
    std::sort(m.history.begin(), m.history.end(), [](const Release &a, const Release &b) { return compareVersions(a.version, b.version) == 1; });
    return m;
}

QString installBlocker(const UpdateManifest &m, const QString &currentVersion, const QDateTime &lastIssuedSeen, const QDateTime &now)
{
    const auto cmp = compareVersions(m.version, currentVersion);
    if (!cmp)
        return QStringLiteral("The update has an invalid version number.");
    if (*cmp <= 0)
        return QStringLiteral("You have the newest version.");
    if (m.channel != QLatin1String(kChannel))
        return QStringLiteral("The update is for another release channel.");
    if (m.expires < now)
        return QStringLiteral("The update information has expired, so it was not trusted. Try again later.");
    if (lastIssuedSeen.isValid() && m.issued < lastIssuedSeen)
        return QStringLiteral("The server offered older update information than seen before, so it was ignored.");
    return {};
}

// ----------------------------------------------------------------------------- manager

UpdateManager::UpdateManager(OnlineSession &session, QString dataDir, QObject *parent)
    : QObject(parent), m_session(session), m_dataDir(std::move(dataDir)), m_keys(builtInUpdateKeys()),
      m_launcher(qEnvironmentVariable("R6STUDIO_LAUNCHER")), m_current(QStringLiteral(R6_VERSION))
{
    loadMemo();
}

UpdateManager::~UpdateManager() { delete m_hash; }

QString UpdateManager::shownVersion() { return QStringLiteral(R6_SHOWN_VERSION); }

QDateTime UpdateManager::currentIssued() const
{
    for (const Release &r : m_releases)
        if (r.version == m_current)
            return r.issued;
    return QDateTime(QDate::fromString(QStringLiteral(R6_BUILD_DATE), Qt::ISODate), QTime());
}

QString UpdateManager::builtInServer() { return QStringLiteral(R6_UPDATE_URL); }

bool UpdateManager::setServer(const QString &origin, QString *error)
{
    if (origin.trimmed().isEmpty()) {
        m_server.clear();
        return true;
    }
    const auto u = normalizeServerUrl(origin, error);
    if (u)
        m_server = *u;
    return u.has_value();
}

QUrl UpdateManager::server() const { return m_server.isEmpty() ? m_session.server() : m_server; }

void UpdateManager::loadMemo()
{
    QFile f(QDir(m_dataDir).filePath(QStringLiteral("update-check.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
    m_lastCheck = QDateTime::fromString(o.value(QStringLiteral("lastCheck")).toString(), Qt::ISODate);
    m_lastIssued = QDateTime::fromString(o.value(QStringLiteral("lastIssued")).toString(), Qt::ISODate);
    m_skipped = o.value(QStringLiteral("skipped")).toString().left(20);
}

void UpdateManager::saveMemo() const
{
    const QJsonObject o{{QStringLiteral("lastCheck"), m_lastCheck.toString(Qt::ISODate)},
                        {QStringLiteral("lastIssued"), m_lastIssued.toString(Qt::ISODate)},
                        {QStringLiteral("skipped"), m_skipped}};
    QDir().mkpath(m_dataDir);
    fileutil::writeAtomic(QDir(m_dataDir).filePath(QStringLiteral("update-check.json")), QJsonDocument(o).toJson(QJsonDocument::Compact), nullptr);
}

void UpdateManager::setState(State s, const QString &message)
{
    m_state = s;
    m_message = message;
    Q_EMIT changed();

    if (!m_background || s == State::Checking || s == State::Downloading)
        return;
    if (s == State::Available && !isSkipped(m_available->version) && canInstall()) {
        install(); // comes back here when it is done
        return;
    }
    m_background = false;
    if (s == State::ReadyToRestart || (s == State::Available && !isSkipped(m_available->version)))
        Q_EMIT backgroundFinished(s == State::ReadyToRestart);
}

bool UpdateManager::configured(QString *why) const
{
    if (m_keys.isEmpty()) {
        if (why) *why = QStringLiteral("This build of R6 STUDIO was made without an update key, so it cannot install updates.");
        return false;
    }
    if (server().isEmpty()) {
        if (why) *why = QStringLiteral("This build of R6 STUDIO has no update server.");
        return false;
    }
    return true;
}

bool UpdateManager::canInstall(QString *why) const
{
    const QFileInfo fi(m_launcher);
    if (m_launcher.isEmpty() || !fi.isFile() || fi.suffix().compare(QLatin1String("exe"), Qt::CaseInsensitive) != 0) {
        if (why) *why = QStringLiteral("Automatic installation works for the single-file R6 STUDIO.exe. Download the new version and replace your copy.");
        return false;
    }
    QTemporaryFile probe(fi.absolutePath() + QStringLiteral("/.r6-write-test-XXXXXX"));
    if (!probe.open()) {
        if (why) *why = QStringLiteral("R6 STUDIO cannot write to %1. Move R6 STUDIO.exe to a folder you own (for example Documents) or update manually.")
                            .arg(QDir::toNativeSeparators(fi.absolutePath()));
        return false;
    }
    return true;
}

void UpdateManager::check()
{
    if (m_state == State::Checking || m_state == State::Downloading || m_state == State::ReadyToRestart)
        return;
    m_background = false;
    startCheck();
}

void UpdateManager::updateInBackground()
{
    if (m_state == State::Checking || m_state == State::Downloading || m_state == State::ReadyToRestart)
        return;
    m_background = true;
    startCheck();
}

bool UpdateManager::launcherIs(const Release &m) const
{
    QFile f(m_launcher);
    if (m_launcher.isEmpty() || !f.open(QIODevice::ReadOnly) || f.size() != m.size)
        return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f) && h.result().toHex() == m.sha256;
}

void UpdateManager::startCheck()
{
    QString why;
    if (!configured(&why)) {
        setState(State::Error, why);
        return;
    }
    setState(State::Checking, QStringLiteral("Checking for updates..."));
    m_session.getUrl(QUrl(server().toString() + QStringLiteral("/v1/desktop/update/%1").arg(QLatin1String(kChannel))), [this](const ApiResult &r) {
        if (r.status == 404) {
            m_lastCheck = QDateTime::currentDateTimeUtc();
            saveMemo();
            setState(State::UpToDate, QStringLiteral("You have the newest version."));
            return;
        }
        if (!r.ok()) {
            setState(State::Error, r.message);
            return;
        }
        QString err;
        const auto m = verifyUpdate(QJsonDocument(r.json).toJson(QJsonDocument::Compact), m_keys, &err);
        m_lastCheck = QDateTime::currentDateTimeUtc();
        if (!m) {
            saveMemo();
            setState(State::Error, err);
            return;
        }
        const QString blocker = installBlocker(*m, m_current, m_lastIssued, QDateTime::currentDateTimeUtc());
        const bool replay = m_lastIssued.isValid() && m->issued < m_lastIssued;
        if (!replay && m->issued > m_lastIssued)
            m_lastIssued = m->issued; // remember the newest signed information ever seen
        if (!replay && m->channel == QLatin1String(kChannel))
            m_releases = QList<Release>{*m} + m->history;
        saveMemo();
        if (blocker.isEmpty()) {
            m_available = static_cast<const Release &>(*m);
            if (launcherIs(*m))
                setState(State::ReadyToRestart, QStringLiteral("Installed. Restart to use it."));
            else
                setState(State::Available, QStringLiteral("There is a new version."));
        } else {
            m_available.reset();
            setState(compareVersions(m->version, m_current).value_or(1) <= 0 ? State::UpToDate : State::Error, blocker);
        }
    }, this);
}

void UpdateManager::install()
{
    QString why;
    if (!m_available || !canInstall(&why)) {
        setState(State::Error, why.isEmpty() ? QStringLiteral("Check for updates first.") : why);
        return;
    }
    if (m_state == State::Downloading)
        return;
    m_target = *m_available;
    download();
}

void UpdateManager::installRelease(const QString &version)
{
    if (m_state == State::Checking || m_state == State::Downloading)
        return;
    QString why;
    if (!canInstall(&why)) {
        setState(State::Error, why);
        return;
    }
    for (const Release &r : std::as_const(m_releases))
        if (r.version == version) {
            m_background = false;
            m_target = r;
            download();
            return;
        }
}

void UpdateManager::download()
{
    m_lock = std::make_unique<QLockFile>(m_launcher + QStringLiteral(".lock"));
    m_lock->setStaleLockTime(0); // only a crashed owner makes it stale, not a slow download
    if (!m_lock->tryLock()) {
        m_lock.reset();
        setState(State::Error, QStringLiteral("Another R6 STUDIO window is installing an update."));
        return;
    }
    if (launcherIs(m_target)) { // installed by another window since the check
        m_lock.reset();
        setState(State::ReadyToRestart, QStringLiteral("Installed. Restart to use it."));
        return;
    }
    const QString target = m_launcher + QStringLiteral(".download");
    QFile::remove(target);
    m_file = new QFile(target, this);
    if (!m_file->open(QIODevice::WriteOnly)) {
        delete m_file;
        m_file = nullptr;
        m_lock.reset();
        setState(State::Error, QStringLiteral("Could not save the download next to R6 STUDIO.exe."));
        return;
    }
    m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_received = 0;
    m_progress = 0;
    QNetworkRequest req(m_target.url);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_session.userAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy); // never https -> http
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(60000);
    m_reply = m_session.network()->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray chunk = m_reply->readAll();
        m_received += chunk.size();
        if (m_received > m_target.size) {
            abortDownload(QStringLiteral("The download is larger than the signed size. It was discarded."));
            return;
        }
        m_hash->addData(chunk);
        m_file->write(chunk);
        const int p = int(m_received * 1000 / std::max<qint64>(1, m_target.size));
        if (p / 10 != m_progress / 10) {
            m_progress = p;
            Q_EMIT changed();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateManager::downloadFinished);
    setState(State::Downloading, QStringLiteral("Downloading..."));
}

void UpdateManager::abortDownload(const QString &message)
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    if (m_file) {
        m_file->close();
        m_file->remove();
        delete m_file;
        m_file = nullptr;
    }
    delete m_hash;
    m_hash = nullptr;
    m_lock.reset();
    setState(State::Error, message);
}

void UpdateManager::downloadFinished()
{
    QNetworkReply *reply = m_reply;
    if (!reply)
        return;
    const bool netOk = reply->error() == QNetworkReply::NoError;
    if (netOk) { // read whatever is left
        const QByteArray rest = reply->readAll();
        m_received += rest.size();
        if (m_received <= m_target.size) {
            m_hash->addData(rest);
            m_file->write(rest);
        }
    }
    reply->deleteLater();
    m_reply = nullptr;
    if (!netOk) {
        abortDownload(QStringLiteral("The download failed. Check your connection and try again."));
        return;
    }
    const QByteArray digest = m_hash->result().toHex();
    if (m_received != m_target.size || digest != m_target.sha256) {
        abortDownload(QStringLiteral("The downloaded file does not match the signed release (size or SHA-256). It was discarded."));
        return;
    }
    const bool written = m_file->flush() && m_file->error() == QFileDevice::NoError;
    m_file->close();
    if (!written || QFileInfo(m_file->fileName()).size() != m_target.size) {
        abortDownload(QStringLiteral("The new version could not be saved. Is the disk full?"));
        return;
    }
    m_file->open(QIODevice::ReadOnly);
    const bool exe = m_file->read(2) == "MZ";
    m_file->close();
    const QString download = m_file->fileName();
    delete m_file;
    m_file = nullptr;
    delete m_hash;
    m_hash = nullptr;
    const auto lock = std::move(m_lock); // released when this function is done
    if (!exe) {
        QFile::remove(download);
        setState(State::Error, QStringLiteral("The downloaded file is not a Windows program. It was discarded."));
        return;
    }

    // Swap: the running launcher can be renamed on Windows. Keep it as ".previous" for rollback.
    // If another version was installed and never started, that one is dropped instead: ".previous"
    // must stay the version that is running now, because it is known to work.
    r6update::State waiting;
    const bool replacesWaiting = r6update::readState(qw(m_launcher), waiting) && !waiting.confirmed && wq(waiting.version) != m_current &&
                                 QFileInfo::exists(wq(r6update::previousPath(qw(m_launcher))));
    const QString prev = replacesWaiting ? m_launcher + QStringLiteral(".unused") : wq(r6update::previousPath(qw(m_launcher)));
    QFile::remove(prev);
    QFile::remove(wq(r6update::failedPath(qw(m_launcher))));
    if (!QFile::rename(m_launcher, prev)) {
        QFile::remove(download);
        setState(State::Error, QStringLiteral("Could not move the current version aside. Is R6 STUDIO.exe read-only?"));
        return;
    }
    if (!QFile::rename(download, m_launcher)) {
        QFile::rename(prev, m_launcher); // undo
        QFile::remove(download);
        setState(State::Error, QStringLiteral("Could not put the new version in place. Nothing was changed."));
        return;
    }
    if (replacesWaiting)
        QFile::remove(prev);
    r6update::State st;
    st.version = qw(m_target.version);
    st.previousVersion = qw(m_current);
    st.confirmed = false;
    st.attempts = 0;
    r6update::writeState(qw(m_launcher), st);
    m_progress = 1000;
    setState(State::ReadyToRestart, QStringLiteral("Installed. Restart to use it."));
}

bool UpdateManager::restart()
{
    if (m_launcher.isEmpty())
        return false;
    return QProcess::startDetached(m_launcher, {}, QFileInfo(m_launcher).absolutePath());
}

QString UpdateManager::previousVersion() const
{
    if (m_launcher.isEmpty() || !QFileInfo::exists(wq(r6update::previousPath(qw(m_launcher)))))
        return {};
    r6update::State st;
    if (r6update::readState(qw(m_launcher), st) && !st.previousVersion.empty())
        return wq(st.previousVersion);
    return QStringLiteral("the previous version");
}

bool UpdateManager::rollBack(QString *error)
{
    const QString prev = wq(r6update::previousPath(qw(m_launcher)));
    if (m_launcher.isEmpty() || !QFileInfo::exists(prev)) {
        if (error) *error = QStringLiteral("No previous version is available.");
        return false;
    }
    const QString newer = m_launcher + QStringLiteral(".newer");
    QFile::remove(newer);
    if (!QFile::rename(m_launcher, newer) || !QFile::rename(prev, m_launcher)) {
        if (!QFileInfo::exists(m_launcher))
            QFile::rename(newer, m_launcher); // undo
        if (error) *error = QStringLiteral("The files could not be swapped. Nothing was changed.");
        return false;
    }
    QFile::remove(wq(r6update::statePath(qw(m_launcher))));
    m_skipped = m_current; // do not offer the version that was just rolled back automatically
    saveMemo();
    return true;
}

QString UpdateManager::confirmStartup(bool *warning)
{
    if (warning)
        *warning = false;
    if (m_launcher.isEmpty())
        return {};
    const std::wstring launcher = qw(m_launcher);
    const QString marker = wq(r6update::rolledBackPath(launcher));
    if (QFileInfo::exists(marker)) {
        QFile f(marker);
        QString failed;
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &line : f.readAll().split('\n'))
                if (line.startsWith("failedVersion="))
                    failed = QString::fromUtf8(line.mid(14)).trimmed().left(20);
        f.close();
        QFile::remove(marker);
        if (!failed.isEmpty()) {
            m_skipped = failed;
            saveMemo();
        }
        if (warning)
            *warning = true;
        return QStringLiteral("The new version did not start correctly, so you have the one before it again.");
    }
    r6update::State st;
    if (!r6update::readState(launcher, st) || st.confirmed || wq(st.version) != m_current)
        return {};
    st.confirmed = true;
    r6update::writeState(launcher, st);
    return compareVersions(m_current, wq(st.previousVersion)) == -1 ? QStringLiteral("You are back on the earlier version.")
                                                                      : QStringLiteral("R6 Studio was updated.");
}

} // namespace r6::online
