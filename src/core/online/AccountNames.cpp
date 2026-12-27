#include "core/online/AccountNames.h"

#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>

namespace r6::online {

namespace {
constexpr int kPerRequest = 30; ///< one request for nearly everyone: that is much faster than several
constexpr int kCheckAgainMs = 30000;
constexpr int kRetryDays = 7;
} // namespace

AccountNames::AccountNames(OnlineSession &session, const QUrl &server, const QString &folder, QObject *parent)
    : QObject(parent), m_session(session), m_server(server), m_file(QDir(folder).filePath(QStringLiteral("account-names.json"))),
      m_again(new QTimer(this))
{
    m_again->setSingleShot(true);
    m_again->setInterval(kCheckAgainMs);
    connect(m_again, &QTimer::timeout, this, [this] { lookUp(m_all); });
    QByteArray bytes;
    if (!fileutil::readAll(m_file, &bytes, nullptr))
        return;
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();
    m_lastSearch = QDateTime::fromString(o.value(QStringLiteral("searched")).toString(), Qt::ISODate);
    m_checkAgain = o.value(QStringLiteral("checkAgain")).toBool();
    const QJsonObject names = o.value(QStringLiteral("names")).toObject();
    for (auto it = names.begin(); it != names.end(); ++it)
        m_names.insert(it.key(), cleanName(it.value().toString()));
}

QString AccountNames::cleanName(const QString &name)
{
    static const QRegularExpression ok(QStringLiteral("^[\\p{L}\\p{N} ._#-]{1,40}$"));
    const QString s = name.simplified();
    return ok.match(s).hasMatch() ? s : QString();
}

void AccountNames::lookUp(const QStringList &accountIds)
{
    static const QRegularExpression isId(QStringLiteral("^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$"));
    if (m_busy) {
        m_later = accountIds;
        return;
    }
    QStringList ids;
    for (const QString &a : accountIds)
        if (const QString id = a.toLower(); isId.match(id).hasMatch() && !ids.contains(id))
            ids << id;
    const bool newAccount = std::any_of(ids.cbegin(), ids.cend(), [this](const QString &id) { return !m_names.contains(id); });
    if (!newAccount && m_again->isActive())
        return; // the second look comes by itself
    if (!newAccount && !m_checkAgain) {
        if (m_lastSearch.isValid() && std::abs(m_lastSearch.daysTo(QDateTime::currentDateTimeUtc())) < kRetryDays)
            return;
        ids.removeIf([this](const QString &id) { return !name(id).isEmpty(); });
    }
    if (ids.isEmpty())
        return;
    m_again->stop();
    m_checkAgain = newAccount;
    m_toAsk = m_all = ids;
    m_busy = true;
    askNext();
}

void AccountNames::stop()
{
    ++m_run;
    m_again->stop();
    m_toAsk.clear();
    m_later.clear();
    m_busy = false;
}

void AccountNames::askNext()
{
    if (m_toAsk.isEmpty()) {
        m_lastSearch = QDateTime::currentDateTimeUtc();
        save();
        m_busy = false;
        if (m_checkAgain)
            m_again->start();
        if (!m_later.isEmpty())
            lookUp(std::exchange(m_later, {}));
        return;
    }
    const QStringList ids = m_toAsk.mid(0, kPerRequest);
    m_toAsk.remove(0, ids.size());
    m_session.requestUrl("POST", QUrl(m_server.toString() + QStringLiteral("/api/player-stats")), {{QStringLiteral("user_ids"), QJsonArray::fromStringList(ids)}}, {},
                         [this, ids, run = m_run](const ApiResult &r) {
        if (run != m_run)
            return;
        // Quiet on failure: accounts that were not answered are asked for at the next start.
        if (!r.ok() || std::none_of(ids.cbegin(), ids.cend(), [&r](const QString &id) { return r.json.contains(id); })) {
            stop();
            return;
        }
        QHash<QString, QString> before;
        for (const QString &id : ids) {
            const QString now = cleanName(r.json.value(id).toObject().value(QStringLiteral("displayName")).toString());
            QString &known = m_names[id]; // stays as it was if the site has no name (any more)
            if (!now.isEmpty() && now != known) {
                before.insert(id, known);
                known = now;
            }
        }
        save();
        if (!before.isEmpty())
            Q_EMIT found(before);
        askNext();
    }, this);
}

void AccountNames::save() const
{
    QJsonObject names;
    for (auto it = m_names.cbegin(); it != m_names.cend(); ++it)
        names.insert(it.key(), it.value());
    const QJsonObject o{{QStringLiteral("searched"), m_lastSearch.toString(Qt::ISODate)}, {QStringLiteral("checkAgain"), m_checkAgain}, {QStringLiteral("names"), names}};
    fileutil::writeAtomic(m_file, QJsonDocument(o).toJson(QJsonDocument::Compact), nullptr);
}

} // namespace r6::online
