#include "core/pro_settings/ProDatabase.h"

#include "core/ini/IniDiff.h"
#include "core/ini/IniDocument.h"
#include "core/presets/PresetImporter.h"
#include "core/sensitivity/SensitivityMath.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

std::optional<int> optInt(const QJsonValue &v)
{
    if (v.isDouble())
        return static_cast<int>(std::lround(v.toDouble()));
    return std::nullopt;
}

QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }

} // namespace

std::optional<double> ProPlayer::cmPer360() const
{
    if (!settings.dpi || !settings.horizontal || !settings.multiplier)
        return std::nullopt;
    return sens::cmPer360(*settings.dpi, *settings.horizontal, *settings.multiplier);
}

bool ProPlayer::plausible() const
{
    const auto cm = cmPer360();
    return !cm || (*cm >= 5.0 && *cm <= 150.0);
}

QString ProPlayer::verificationLabel(const QString &v)
{
    if (v == QLatin1String("sourced"))
        return QStringLiteral("Sourced");
    if (v == QLatin1String("unverified"))
        return QStringLiteral("Unverified");
    if (v == QLatin1String("recommended"))
        return QStringLiteral("R6 STUDIO pick");
    return QStringLiteral("Community");
}

QString profilecat::label(const QString &c)
{
    if (c == Pro) return QStringLiteral("Pro");
    if (c == Creator) return QStringLiteral("Content creator");
    if (c == Custom) return QStringLiteral("Added by you");
    if (c == Recommended) return QStringLiteral("Recommended");
    return QStringLiteral("Community");
}

QJsonObject ProPlayer::toJson() const
{
    QJsonObject s = settings.toJson();
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("team"), team.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(team));
    o.insert(QStringLiteral("country"), country.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(country));
    o.insert(QStringLiteral("region"), region.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(region));
    o.insert(QStringLiteral("category"), category);
    if (!description.isEmpty())
        o.insert(QStringLiteral("description"), description);
    for (const char *k : {"dpi", "horizontal", "vertical", "multiplier", "fov", "aspectRatio", "ads", "adsGlobal", "adsUseSpecific", "adsMultiplier",
                          "xFactorAiming", "legacyAds", "overall"})
        if (s.contains(QLatin1String(k)))
            o.insert(QLatin1String(k), s.value(QLatin1String(k)));
    o.insert(QStringLiteral("resolution"), resolution.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(resolution));
    o.insert(QStringLiteral("pollingRate"), pollingRate ? QJsonValue(*pollingRate) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("windowsSensitivity"), windowsSensitivity ? QJsonValue(*windowsSensitivity) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("verification"), verification);
    o.insert(QStringLiteral("source"), QJsonObject{{QStringLiteral("name"), sourceName}, {QStringLiteral("url"), sourceUrl}, {QStringLiteral("retrieved"), retrieved}});
    o.insert(QStringLiteral("lastVerified"), lastVerified.isValid() ? QJsonValue(lastVerified.toString(Qt::ISODate)) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("notes"), notes);
    if (!game.isEmpty())
        o.insert(QStringLiteral("game"), iniValuesToJson(game));
    if (!asOf.isEmpty())
        o.insert(QStringLiteral("asOf"), asOf);
    return o;
}

ProPlayer ProPlayer::fromJson(const QJsonObject &o)
{
    ProPlayer p;
    p.id = str(o, "id");
    p.name = str(o, "name").trimmed();
    p.team = str(o, "team");
    p.country = str(o, "country");
    p.region = str(o, "region");
    p.settings = SensitivityProfile::fromJson(o);
    p.resolution = str(o, "resolution");
    p.pollingRate = optInt(o.value(QStringLiteral("pollingRate")));
    p.windowsSensitivity = optInt(o.value(QStringLiteral("windowsSensitivity")));
    p.verification = str(o, "verification");
    if (p.verification != QLatin1String("sourced") && p.verification != QLatin1String("unverified") && p.verification != QLatin1String("recommended"))
        p.verification = QStringLiteral("community");
    p.description = str(o, "description");
    p.category = str(o, "category");
    if (p.category == QLatin1String("friend")) // a group older versions had
        p.category = profilecat::Custom;
    if (p.category != profilecat::Pro && p.category != profilecat::Creator && p.category != profilecat::Community
        && p.category != profilecat::Custom && p.category != profilecat::Recommended)
        p.category = (p.verification == QLatin1String("sourced") || p.verification == QLatin1String("unverified")) ? profilecat::Pro : profilecat::Community;
    const QJsonObject src = o.value(QStringLiteral("source")).toObject();
    p.sourceName = src.value(QStringLiteral("name")).toString();
    p.sourceUrl = src.value(QStringLiteral("url")).toString();
    p.retrieved = src.value(QStringLiteral("retrieved")).toString();
    p.lastVerified = QDate::fromString(str(o, "lastVerified"), Qt::ISODate);
    p.notes = str(o, "notes");
    p.game = iniValuesFromJson(o.value(QStringLiteral("game")).toObject());
    p.asOf = str(o, "asOf");
    p.alsoPro = str(o, "alsoPro");
    for (const QJsonValue &v : o.value(QStringLiteral("was")).toArray())
        p.was << v.toString();
    if (p.id.isEmpty()) {
        static const QRegularExpression nonAlnum(QStringLiteral("[^a-z0-9]+"));
        p.id = (p.name + QLatin1Char('-') + p.team).toLower().replace(nonAlnum, QStringLiteral("-"));
    }
    return p;
}

int ProDatabase::parseFile(const QString &path, bool userFile, QList<ProPlayer> &into, QString *error) const
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1").arg(QDir::toNativeSeparators(path));
        return -1;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), pe.errorString());
        return -1;
    }
    QJsonArray arr;
    if (doc.isArray())
        arr = doc.array();
    else
        arr = doc.object().value(QStringLiteral("players")).toArray();
    int n = 0;
    for (const QJsonValue &v : arr) {
        ProPlayer p = ProPlayer::fromJson(v.toObject());
        if (p.name.isEmpty())
            continue;
        p.userAdded = userFile;
        into.append(p);
        ++n;
    }
    return n;
}

void ProDatabase::load(const QString &embeddedPath, const QStringList &extraDirs, const QString &userFile)
{
    m_userFile = userFile;
    m_errors.clear();
    QList<ProPlayer> all;
    QString err;
    QStringList folderFiles;
    for (const QString &dir : extraDirs)
        for (const QFileInfo &fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name))
            if (!fileutil::samePath(fi.absoluteFilePath(), userFile))
                folderFiles << fi.absoluteFilePath();
    // The embedded database is skipped when an editable copy of the same file sits in a data folder
    // (the normal layout), so the ~50 players are parsed once instead of twice.
    const QString embeddedName = QFileInfo(embeddedPath).fileName();
    const bool hasCopy = std::any_of(folderFiles.begin(), folderFiles.end(),
                                     [&](const QString &f) { return QFileInfo(f).fileName().compare(embeddedName, Qt::CaseInsensitive) == 0; });
    if (!hasCopy && !embeddedPath.isEmpty() && parseFile(embeddedPath, false, all, &err) < 0)
        m_errors << err;
    for (const QString &file : folderFiles)
        if (parseFile(file, false, all, &err) < 0)
            m_errors << err;
    if (QFile::exists(userFile) && parseFile(userFile, true, all, &err) < 0)
        m_errors << err;

    // Later sources override earlier ones with the same id (e.g. an updated file next to the exe).
    QHash<QString, int> index;
    m_players.clear();
    for (const ProPlayer &p : all) {
        if (index.contains(p.id) && (!p.userAdded || m_players[index.value(p.id)].userAdded)) { // the user's file never replaces a pro
            m_players[index.value(p.id)] = p;
        } else if (!index.contains(p.id)) {
            index.insert(p.id, m_players.size());
            m_players.append(p);
        }
    }
}

const ProPlayer *ProDatabase::find(const QString &id) const
{
    for (const ProPlayer &p : m_players)
        if (p.id == id)
            return &p;
    for (const ProPlayer &p : m_recommended)
        if (p.id == id)
            return &p;
    return nullptr;
}

int ProDatabase::count(const QString &category) const
{
    if (category == profilecat::Recommended)
        return m_recommended.size();
    int n = 0;
    for (const ProPlayer &p : m_players)
        n += p.category == category;
    return n;
}

namespace {

QString slugOf(const QString &s)
{
    static const QRegularExpression nonAlnum(QStringLiteral("[^a-z0-9]+"));
    QString out = s.toLower();
    out.replace(nonAlnum, QStringLiteral("-"));
    while (out.startsWith(QLatin1Char('-'))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char('-'))) out.chop(1);
    return out.isEmpty() ? QStringLiteral("profile") : out;
}

} // namespace

QList<ProPlayer> ProDatabase::parseProfileFile(const QString &path, const QString &category, QString *error)
{
    QList<ProPlayer> out;
    const QFileInfo fi(path);
    const QString ext = fi.suffix().toLower();
    const QString idBase = category + QLatin1Char(':') + slugOf(fi.completeBaseName());

    // Optional sidecar with display information.
    QJsonObject meta;
    const QString metaPath = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".meta.json");
    if (QFile mf(metaPath); mf.open(QIODevice::ReadOnly))
        meta = QJsonDocument::fromJson(mf.readAll()).object();

    if (ext == QLatin1String("json")) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("Cannot open %1").arg(fi.fileName());
            return out;
        }
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError) {
            if (error) *error = QStringLiteral("%1: %2").arg(fi.fileName(), pe.errorString());
            return out;
        }
        QJsonArray arr;
        if (doc.isArray())
            arr = doc.array();
        else if (doc.object().contains(QStringLiteral("players")))
            arr = doc.object().value(QStringLiteral("players")).toArray();
        else
            arr.append(doc.object());
        for (const QJsonValue &v : arr) {
            ProPlayer p = ProPlayer::fromJson(v.toObject());
            if (p.name.isEmpty())
                continue;
            p.category = category;
            p.id = arr.size() > 1 ? category + QLatin1Char(':') + slugOf(p.id) : idBase;
            if (category == profilecat::Recommended)
                p.verification = QStringLiteral("recommended");
            else if (p.verification != QLatin1String("sourced"))
                p.verification = QStringLiteral("community");
            p.filePath = fi.absoluteFilePath();
            out.append(p);
        }
        if (out.isEmpty() && error)
            *error = QStringLiteral("%1 contains no profile with a name.").arg(fi.fileName());
        return out;
    }

    // INI / CFG / TXT: identify sensitivity values with the preset importer.
    const PresetImportResult r = PresetImporter::importFile(path);
    if (!r.ok()) {
        if (error) *error = QStringLiteral("%1: %2").arg(fi.fileName(), r.error);
        return out;
    }
    ProPlayer p;
    p.id = idBase;
    p.category = category;
    p.verification = category == profilecat::Recommended ? QStringLiteral("recommended") : QStringLiteral("community");
    p.settings = r.presets.first().settings;
    p.game = r.presets.first().game;
    p.name = fi.completeBaseName();
    p.sourceName = fi.fileName();
    p.filePath = fi.absoluteFilePath();
    if (ext == QLatin1String("ini")) {
        if (const auto doc = IniDocument::load(path, nullptr)) {
            const auto w = doc->findValue(QStringLiteral("ResolutionWidth"));
            const auto h = doc->findValue(QStringLiteral("ResolutionHeight"));
            if (w && h && w->toInt() > 0 && h->toInt() > 0)
                p.resolution = QStringLiteral("%1x%2").arg(*w, *h);
        }
    }
    // Sidecar values win over what was parsed (DPI is never stored in GameSettings.ini).
    if (!meta.isEmpty()) {
        const ProPlayer m = ProPlayer::fromJson(meta);
        if (!m.name.isEmpty()) p.name = m.name;
        if (!m.description.isEmpty()) p.description = m.description;
        if (!m.team.isEmpty()) p.team = m.team;
        if (!m.country.isEmpty()) p.country = m.country;
        if (!m.region.isEmpty()) p.region = m.region;
        if (!m.sourceName.isEmpty()) p.sourceName = m.sourceName;
        if (!m.sourceUrl.isEmpty()) p.sourceUrl = m.sourceUrl;
        if (!m.notes.isEmpty()) p.notes = m.notes;
        if (!m.resolution.isEmpty()) p.resolution = m.resolution;
        if (m.lastVerified.isValid()) p.lastVerified = m.lastVerified;
        if (m.settings.dpi) p.settings.dpi = m.settings.dpi;
        if (m.settings.fov) p.settings.fov = m.settings.fov;
        if (!m.settings.aspectRatio.isEmpty()) p.settings.aspectRatio = m.settings.aspectRatio;
    }
    if (!p.lastVerified.isValid())
        p.lastVerified = fi.lastModified().date();
    out.append(p);
    return out;
}

namespace {
/// Profiles in the user's own folder get a distinct id ("custom:user-<file>") so they can never
/// collide with a bundled file of the same name, and the id stays stable across restarts.
QString userProfileId(const QString &id)
{
    const int colon = id.indexOf(QLatin1Char(':'));
    return colon < 0 ? QStringLiteral("user-") + id : id.left(colon + 1) + QStringLiteral("user-") + id.mid(colon + 1);
}
} // namespace

void ProDatabase::loadFolders(const QList<Folder> &folders, const QString &overridesFile)
{
    m_overridesFile = overridesFile;
    m_overrides.clear();
    if (QFile f(overridesFile); f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = root.begin(); it != root.end(); ++it) {
            const QJsonObject o = it.value().toObject();
            ProfileOverride ov;
            ov.name = o.value(QStringLiteral("name")).toString();
            ov.description = o.value(QStringLiteral("description")).toString();
            if (o.value(QStringLiteral("dpi")).isDouble())
                ov.dpi = o.value(QStringLiteral("dpi")).toInt();
            m_overrides.insert(it.key(), ov);
        }
    }

    m_players.erase(std::remove_if(m_players.begin(), m_players.end(), [](const ProPlayer &p) { return !p.filePath.isEmpty(); }), m_players.end());
    m_recommended.clear();
    static const QStringList patterns = {QStringLiteral("*.ini"), QStringLiteral("*.cfg"), QStringLiteral("*.txt"), QStringLiteral("*.json")};
    QSet<QString> ids;
    for (const Folder &folder : folders) {
        for (const QFileInfo &fi : QDir(folder.path).entryInfoList(patterns, QDir::Files, QDir::Name)) {
            if (fi.fileName().endsWith(QStringLiteral(".meta.json"), Qt::CaseInsensitive))
                continue;
            QString err;
            for (ProPlayer p : parseProfileFile(fi.absoluteFilePath(), folder.category, &err)) {
                if (folder.own)
                    p.id = userProfileId(p.id);
                if (ids.contains(p.id))
                    p.id += QStringLiteral("-") + QString::number(ids.size());
                ids.insert(p.id);
                p.deletable = folder.own;
                applyOverrides(p);
                (folder.category == profilecat::Recommended ? m_recommended : m_players).append(p);
            }
            if (!err.isEmpty())
                m_errors << err;
        }
    }
}

void ProDatabase::applyRemote(const QStringList &hidden, const QList<ProPlayer> &added)
{
    const QSet<QString> gone(hidden.begin(), hidden.end());
    m_players.removeIf([&](const ProPlayer &p) { return !p.canEdit() && gone.contains(p.id); });
    for (const ProPlayer &p : added)
        if (!find(p.id))
            m_players.append(p);
}

void ProDatabase::applyOverrides(ProPlayer &p) const
{
    const auto it = m_overrides.constFind(p.id);
    if (it == m_overrides.constEnd() || !p.deletable) // edits of other people's settings, made in older versions, no longer count
        return;
    if (!it->name.isEmpty()) p.name = it->name;
    if (!it->description.isEmpty()) p.description = it->description;
    if (it->dpi) p.settings.dpi = it->dpi;
}

bool ProDatabase::setOverride(const QString &id, const ProfileOverride &o, QString *error)
{
    if (const ProPlayer *p = find(id); !p || !p->deletable) {
        if (error) *error = QStringLiteral("Only players you added can be changed. Copy it to your presets instead.");
        return false;
    }
    m_overrides.insert(id, o);
    QJsonObject root;
    for (auto it = m_overrides.cbegin(); it != m_overrides.cend(); ++it) {
        QJsonObject e;
        if (!it->name.isEmpty()) e.insert(QStringLiteral("name"), it->name);
        if (!it->description.isEmpty()) e.insert(QStringLiteral("description"), it->description);
        if (it->dpi) e.insert(QStringLiteral("dpi"), *it->dpi);
        root.insert(it.key(), e);
    }
    QDir().mkpath(QFileInfo(m_overridesFile).absolutePath());
    if (!fileutil::writeAtomic(m_overridesFile, QJsonDocument(root).toJson(QJsonDocument::Indented), error))
        return false;
    for (QList<ProPlayer> *list : {&m_players, &m_recommended})
        for (ProPlayer &p : *list)
            if (p.id == id)
                applyOverrides(p);
    return true;
}

std::optional<ProPlayer> ProDatabase::addProfileFromFile(const QString &sourcePath, const QString &category, const QString &name,
                                                         const QString &description, std::optional<int> dpi, const QString &userDir, QString *error)
{
    const QList<ProPlayer> parsed = parseProfileFile(sourcePath, category, error);
    if (parsed.isEmpty())
        return std::nullopt;
    ProPlayer p = parsed.first();
    if (!name.trimmed().isEmpty()) p.name = name.trimmed();
    p.description = description.trimmed();
    if (dpi) p.settings.dpi = dpi;
    p.sourceName = QFileInfo(sourcePath).fileName();
    p.lastVerified = QDate::currentDate();
    QDir().mkpath(userDir);
    QString file = QDir(userDir).filePath(slugOf(p.name) + QStringLiteral(".json"));
    for (int n = 2; QFile::exists(file); ++n)
        file = QDir(userDir).filePath(QStringLiteral("%1-%2.json").arg(slugOf(p.name)).arg(n));
    QJsonObject o = p.toJson();
    o.insert(QStringLiteral("format"), QStringLiteral("r6studio-profile"));
    o.insert(QStringLiteral("version"), 1);
    o.remove(QStringLiteral("id"));
    if (!fileutil::writeAtomic(file, QJsonDocument(o).toJson(QJsonDocument::Indented), error))
        return std::nullopt;
    QList<ProPlayer> saved = parseProfileFile(file, category, error);
    if (saved.isEmpty())
        return std::nullopt;
    ProPlayer result = saved.first();
    result.id = userProfileId(result.id);
    result.deletable = true;
    applyOverrides(result);
    if (category == profilecat::Recommended)
        m_recommended.append(result);
    else
        m_players.append(result);
    return result;
}

bool ProDatabase::removeProfileFile(const QString &id, QString *error)
{
    for (QList<ProPlayer> *list : {&m_players, &m_recommended}) {
        for (int i = 0; i < list->size(); ++i) {
            if ((*list)[i].id != id)
                continue;
            const ProPlayer &p = (*list)[i];
            if (!p.deletable || p.filePath.isEmpty()) {
                if (error) *error = QStringLiteral("Only players you added can be deleted.");
                return false;
            }
            const auto sharing = std::count_if(list->begin(), list->end(), [&](const ProPlayer &o) { return o.filePath == p.filePath; });
            if (sharing > 1) {
                if (error)
                    *error = QStringLiteral("%1 holds %2 profiles. Remove the file from your profiles folder to delete them together.")
                                 .arg(QDir::toNativeSeparators(p.filePath))
                                 .arg(sharing);
                return false;
            }
            if (QFile::exists(p.filePath) && !QFile::remove(p.filePath)) {
                if (error) *error = QStringLiteral("Could not delete %1").arg(QDir::toNativeSeparators(p.filePath));
                return false;
            }
            // The optional display sidecar belongs to the profile file.
            const QFileInfo fi(p.filePath);
            QFile::remove(fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".meta.json"));
            list->removeAt(i);
            return true;
        }
    }
    if (error) *error = QStringLiteral("Profile not found.");
    return false;
}

QStringList ProDatabase::teams() const
{
    QSet<QString> s;
    for (const ProPlayer &p : m_players)
        if (!p.team.isEmpty())
            s.insert(p.team);
    QStringList l(s.begin(), s.end());
    l.sort(Qt::CaseInsensitive);
    return l;
}

QStringList ProDatabase::regions() const
{
    QSet<QString> s;
    for (const ProPlayer &p : m_players)
        if (!p.region.isEmpty())
            s.insert(p.region);
    QStringList l(s.begin(), s.end());
    l.sort(Qt::CaseInsensitive);
    return l;
}

bool ProDatabase::saveUser(QString *error) const
{
    QJsonArray arr;
    for (const ProPlayer &p : m_players)
        if (p.userAdded)
            arr.append(p.toJson());
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-pro-db")},
                     {QStringLiteral("version"), 1},
                     {QStringLiteral("description"), QStringLiteral("Community (user-added) player settings. Not verified against a published source.")},
                     {QStringLiteral("players"), arr}};
    QDir().mkpath(QFileInfo(m_userFile).absolutePath());
    return fileutil::writeAtomic(m_userFile, QJsonDocument(root).toJson(QJsonDocument::Indented), error);
}

bool ProDatabase::addOrUpdateCommunity(ProPlayer p, QString *error)
{
    if (p.name.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("A player name is required.");
        return false;
    }
    p.userAdded = true;
    p.verification = QStringLiteral("community");
    if (p.category != profilecat::Community && p.category != profilecat::Custom)
        p.category = profilecat::Custom;
    const ProPlayer *existingEntry = p.id.isEmpty() ? nullptr : find(p.id);
    if (!existingEntry || !existingEntry->userAdded) {
        // New community entry: allocate a unique id (never overwrites a sourced player).
        static const QRegularExpression nonAlnum(QStringLiteral("[^a-z0-9]+"));
        const QString base = QStringLiteral("community-") + p.name.toLower().replace(nonAlnum, QStringLiteral("-"));
        QString id = base;
        int n = 2;
        while (find(id))
            id = base + QLatin1Char('-') + QString::number(n++);
        p.id = id;
    }
    if (!p.lastVerified.isValid())
        p.lastVerified = QDate::currentDate();
    bool replaced = false;
    for (ProPlayer &existing : m_players) {
        if (existing.id == p.id && existing.userAdded) {
            existing = p;
            replaced = true;
        }
    }
    if (!replaced)
        m_players.append(p);
    return saveUser(error);
}

bool ProDatabase::removeCommunity(const QString &id, QString *error)
{
    for (int i = 0; i < m_players.size(); ++i) {
        if (m_players[i].id == id) {
            if (!m_players[i].userAdded) {
                if (error) *error = QStringLiteral("Only players you added can be deleted.");
                return false;
            }
            m_players.removeAt(i);
            return saveUser(error);
        }
    }
    if (error) *error = QStringLiteral("Player not found.");
    return false;
}

int ProDatabase::importFile(const QString &path, QString *error)
{
    QList<ProPlayer> imported;
    if (parseFile(path, true, imported, error) < 0)
        return -1;
    int n = 0;
    for (ProPlayer p : imported) {
        p.id.clear(); // always stored as a new community entry
        if (p.category != profilecat::Custom)
            p.category = profilecat::Community;
        QString err;
        if (addOrUpdateCommunity(p, &err))
            ++n;
    }
    if (n == 0 && error && error->isEmpty())
        *error = QStringLiteral("No players were found in the file.");
    return n;
}

bool ProDatabase::exportPlayers(const QList<ProPlayer> &players, const QString &path, QString *error)
{
    QJsonArray arr;
    for (const ProPlayer &p : players)
        arr.append(p.toJson());
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-pro-db")}, {QStringLiteral("version"), 1}, {QStringLiteral("players"), arr}};
    return fileutil::writeAtomic(path, QJsonDocument(root).toJson(QJsonDocument::Indented), error);
}

} // namespace r6
