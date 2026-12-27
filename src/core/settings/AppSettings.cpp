#include "core/settings/AppSettings.h"

#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <algorithm>

namespace r6 {

namespace {

QJsonArray toArray(const QStringList &l)
{
    QJsonArray a;
    for (const QString &s : l)
        a.append(s);
    return a;
}

QStringList fromArray(const QJsonValue &v)
{
    QStringList l;
    for (const QJsonValue &x : v.toArray())
        if (!x.toString().isEmpty())
            l << x.toString();
    return l;
}

} // namespace

AppSettings::AppSettings(QString file) : m_file(std::move(file)) {}

void AppSettings::resetPreferences()
{
    const auto keepProfile = activeProfile;
    const auto keepProfileName = activeProfileName;
    const auto keepFavorites = favoritePros;
    const auto keepRecent = recentImports;
    const auto keepHistory = history;
    const auto keepCustomThemes = appearance.customThemes; // saved themes are user data, not preferences
    const auto keepMouseDpi = mouseDpi;
    const auto keepAccountNames = accountNames;
    const auto keepServer = onlineServer; // where the account lives, not a preference
    *this = AppSettings(m_file);
    activeProfile = keepProfile;
    activeProfileName = keepProfileName;
    favoritePros = keepFavorites;
    recentImports = keepRecent;
    history = keepHistory;
    appearance.customThemes = keepCustomThemes;
    mouseDpi = keepMouseDpi;
    accountNames = keepAccountNames;
    onlineServer = keepServer;
}

bool AppSettings::load(QString *error)
{
    QFile f(m_file);
    if (!f.exists())
        return true;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    f.close();
    if (pe.error != QJsonParseError::NoError) {
        const QString aside = m_file + QStringLiteral(".corrupt");
        QFile::remove(aside);
        QFile::copy(m_file, aside);
        if (error) *error = QStringLiteral("settings.json could not be read (%1); defaults are used and a copy was kept.").arg(pe.errorString());
        return false;
    }
    m_raw = doc.object();
    const QJsonObject g = m_raw.value(QStringLiteral("general")).toObject();
    startTab = std::max(0, g.value(QStringLiteral("startTab")).toInt(0)); // MainWindow knows which tabs exist
    rememberLastTab = g.value(QStringLiteral("rememberLastTab")).toBool(true);
    lastTab = std::max(0, g.value(QStringLiteral("lastTab")).toInt(0));
    startMaximized = g.value(QStringLiteral("startMaximized")).toBool(false);
    rescanOnStartup = g.value(QStringLiteral("rescanOnStartup")).toBool(true);
    showTooltips = g.value(QStringLiteral("showTooltips")).toBool(true);
    toastSeconds = std::clamp(g.value(QStringLiteral("toastSeconds")).toInt(4), 2, 15);
    confirmPresetDelete = g.value(QStringLiteral("confirmPresetDelete")).toBool(true);

    const QJsonObject game = m_raw.value(QStringLiteral("game")).toObject();
    autoDetectGame = game.value(QStringLiteral("autoDetect")).toBool(true);
    manualGameDir = game.value(QStringLiteral("manualDir")).toString();

    const QJsonObject cfg = m_raw.value(QStringLiteral("configs")).toObject();
    manualConfigDirs = fromArray(cfg.value(QStringLiteral("manualDirs")));
    deselectedTargets = fromArray(cfg.value(QStringLiteral("deselected")));
    primaryTarget = cfg.value(QStringLiteral("primary")).toString();
    accountNames.clear();
    const QJsonObject names = cfg.value(QStringLiteral("names")).toObject();
    for (auto it = names.begin(); it != names.end(); ++it)
        if (!it.value().toString().trimmed().isEmpty())
            accountNames.insert(it.key(), it.value().toString().trimmed());

    const QJsonObject bk = m_raw.value(QStringLiteral("backup")).toObject();
    backupDir = bk.value(QStringLiteral("dir")).toString();
    maxBackupsPerFile = std::clamp(bk.value(QStringLiteral("maxPerFile")).toInt(0), 0, 1000);

    const QJsonObject ie = m_raw.value(QStringLiteral("importExport")).toObject();
    exportDir = ie.value(QStringLiteral("exportDir")).toString();
    copyFormat = ie.value(QStringLiteral("copyFormat")).toString(QStringLiteral("ini"));
    exportFormat = ie.value(QStringLiteral("exportFormat")).toString(QStringLiteral("json"));

    appearance = AppearanceSettings::fromJson(m_raw.value(QStringLiteral("appearance")).toObject());
    const QJsonObject prof = m_raw.value(QStringLiteral("profile")).toObject();
    activeProfile = SensitivityProfile::fromJson(prof.value(QStringLiteral("settings")).toObject());
    activeProfileName = prof.value(QStringLiteral("name")).toString(QStringLiteral("My settings"));
    favoritePros = fromArray(m_raw.value(QStringLiteral("favoritePros")));
    mouseDpi.reset();
    if (const QJsonValue md = m_raw.value(QStringLiteral("mouseDpi")); md.isDouble() && md.toInt() >= 50 && md.toInt() <= 64000)
        mouseDpi = md.toInt();

    recentImports.clear();
    for (const QJsonValue &v : m_raw.value(QStringLiteral("recentImports")).toArray()) {
        const QJsonObject o = v.toObject();
        recentImports.append({o.value(QStringLiteral("path")).toString(),
                              QDateTime::fromString(o.value(QStringLiteral("when")).toString(), Qt::ISODate),
                              o.value(QStringLiteral("kind")).toString()});
    }
    history.clear();
    for (const QJsonValue &v : m_raw.value(QStringLiteral("history")).toArray()) {
        const QJsonObject o = v.toObject();
        HistoryEntry h;
        h.when = QDateTime::fromString(o.value(QStringLiteral("when")).toString(), Qt::ISODate);
        h.summary = o.value(QStringLiteral("summary")).toString();
        h.original = SensitivityProfile::fromJson(o.value(QStringLiteral("original")).toObject());
        h.result = SensitivityProfile::fromJson(o.value(QStringLiteral("result")).toObject());
        h.percent = o.value(QStringLiteral("percent")).toDouble();
        history.append(h);
    }
    const QJsonObject online = m_raw.value(QStringLiteral("online")).toObject();
    onlineServer = online.value(QStringLiteral("server")).toString().left(200);
    onlineAutoSync = online.value(QStringLiteral("autoSync")).toBool(true);
    updateAutoCheck = online.value(QStringLiteral("updateCheck")).toBool(true);
    updatesHeldBack = m_raw.value(QStringLiteral("updatesHeldBack")).toBool(false);
    shareUse = m_raw.value(QStringLiteral("shareUse")).toBool(true);
    findAccountNames = m_raw.value(QStringLiteral("findAccountNames")).toBool(true);
    closedNews = m_raw.value(QStringLiteral("closedNews")).toString().left(60);
    windowGeometry = QByteArray::fromBase64(m_raw.value(QStringLiteral("window")).toObject().value(QStringLiteral("geometry")).toString().toLatin1());
    return true;
}

bool AppSettings::save(QString *error) const
{
    QJsonObject root = m_raw;
    root.insert(QStringLiteral("format"), QStringLiteral("r6studio-settings"));
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("general"), QJsonObject{{QStringLiteral("startTab"), startTab},
                                                       {QStringLiteral("rememberLastTab"), rememberLastTab},
                                                       {QStringLiteral("lastTab"), lastTab},
                                                       {QStringLiteral("startMaximized"), startMaximized},
                                                       {QStringLiteral("rescanOnStartup"), rescanOnStartup},
                                                       {QStringLiteral("showTooltips"), showTooltips},
                                                       {QStringLiteral("toastSeconds"), toastSeconds},
                                                       {QStringLiteral("confirmPresetDelete"), confirmPresetDelete}});
    root.insert(QStringLiteral("game"), QJsonObject{{QStringLiteral("autoDetect"), autoDetectGame}, {QStringLiteral("manualDir"), manualGameDir}});
    QJsonObject names;
    for (auto it = accountNames.cbegin(); it != accountNames.cend(); ++it)
        names.insert(it.key(), it.value());
    root.insert(QStringLiteral("configs"), QJsonObject{{QStringLiteral("names"), names},
                                                       {QStringLiteral("manualDirs"), toArray(manualConfigDirs)},
                                                       {QStringLiteral("deselected"), toArray(deselectedTargets)},
                                                       {QStringLiteral("primary"), primaryTarget}});
    root.insert(QStringLiteral("backup"), QJsonObject{{QStringLiteral("dir"), backupDir}, {QStringLiteral("maxPerFile"), maxBackupsPerFile}});
    root.insert(QStringLiteral("importExport"), QJsonObject{{QStringLiteral("exportDir"), exportDir},
                                                            {QStringLiteral("copyFormat"), copyFormat},
                                                            {QStringLiteral("exportFormat"), exportFormat}});
    root.insert(QStringLiteral("appearance"), appearance.toJson());
    root.insert(QStringLiteral("profile"), QJsonObject{{QStringLiteral("name"), activeProfileName}, {QStringLiteral("settings"), activeProfile.toJson()}});
    root.insert(QStringLiteral("favoritePros"), toArray(favoritePros));
    root.insert(QStringLiteral("online"), QJsonObject{{QStringLiteral("server"), onlineServer}, {QStringLiteral("autoSync"), onlineAutoSync}, {QStringLiteral("updateCheck"), updateAutoCheck}});
    // Not inside "online": versions before 1.6.0 rewrite that block, but keep keys they don't know.
    root.insert(QStringLiteral("updatesHeldBack"), updatesHeldBack);
    root.insert(QStringLiteral("shareUse"), shareUse);
    root.insert(QStringLiteral("findAccountNames"), findAccountNames);
    root.insert(QStringLiteral("closedNews"), closedNews);
    if (mouseDpi)
        root.insert(QStringLiteral("mouseDpi"), *mouseDpi);
    else
        root.remove(QStringLiteral("mouseDpi"));
    QJsonArray recent;
    for (const RecentImport &r : recentImports)
        recent.append(QJsonObject{{QStringLiteral("path"), r.path}, {QStringLiteral("when"), r.when.toString(Qt::ISODate)}, {QStringLiteral("kind"), r.kind}});
    root.insert(QStringLiteral("recentImports"), recent);
    QJsonArray hist;
    for (const HistoryEntry &h : history)
        hist.append(QJsonObject{{QStringLiteral("when"), h.when.toString(Qt::ISODate)},
                                {QStringLiteral("summary"), h.summary},
                                {QStringLiteral("original"), h.original.toJson()},
                                {QStringLiteral("result"), h.result.toJson()},
                                {QStringLiteral("percent"), h.percent}});
    root.insert(QStringLiteral("history"), hist);
    root.insert(QStringLiteral("window"), QJsonObject{{QStringLiteral("geometry"), QString::fromLatin1(windowGeometry.toBase64())}});
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    return fileutil::writeAtomic(m_file, QJsonDocument(root).toJson(QJsonDocument::Indented), error);
}

void AppSettings::addRecentImport(const QString &path, const QString &kind)
{
    for (int i = recentImports.size() - 1; i >= 0; --i)
        if (fileutil::samePath(recentImports[i].path, path))
            recentImports.removeAt(i);
    recentImports.prepend({path, QDateTime::currentDateTime(), kind});
    while (recentImports.size() > 12)
        recentImports.removeLast();
}

void AppSettings::addHistory(const HistoryEntry &e)
{
    history.prepend(e);
    while (history.size() > 50)
        history.removeLast();
}

} // namespace r6
