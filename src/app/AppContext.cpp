#include "app/AppContext.h"

#include "core/ini/IniDiff.h"
#include "core/ini/IniDocument.h"
#include "core/ini/ScreenSettings.h"
#include "core/online/AccountNames.h"
#include "core/online/AppClient.h"
#include "core/online/LibrarySync.h"
#include "core/online/OnlineSession.h"
#include "core/online/Updates.h"
#include "core/utilities/FileUtil.h"
#include "core/utilities/Paths.h"
#include "ui/theme/ThemeManager.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <chrono>

namespace r6 {

AppContext::AppContext(QObject *parent) : QObject(parent), m_saveTimer(new QTimer(this))
{
    m_settings = std::make_unique<AppSettings>(Paths::settingsFile());
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(400);
    connect(m_saveTimer, &QTimer::timeout, this, &AppContext::saveNow);
}

AppContext::~AppContext() { saveNow(); }

void AppContext::initialize()
{
    QString err;
    if (!m_settings->load(&err))
        QTimer::singleShot(1200, this, [this, err] { notify(ToastType::Warning, QStringLiteral("Settings reset"), err); });

    // Earlier versions accepted any folder as the "game folder". If it was set to the Siege settings
    // folder (Documents\My Games\Rainbow Six - Siege), every GameSettings.ini in it was treated as a
    // protected game file and could not be updated. That folder is not the game: clear the setting.
    if (!m_settings->manualGameDir.isEmpty() && ConfigDiscovery::isSettingsFolder(m_settings->manualGameDir)
        && !GameDetector::isGameInstallation(m_settings->manualGameDir)) {
        const QString wrong = QDir::toNativeSeparators(m_settings->manualGameDir);
        m_settings->manualGameDir.clear();
        settingsEdited();
        QTimer::singleShot(1500, this, [this, wrong] {
            notify(ToastType::Info, QStringLiteral("Game folder setting corrected"),
                   QStringLiteral("%1 is your Siege settings folder, not the game installation, so it is no longer used as the game folder. "
                                  "Your settings files there can be updated normally.")
                       .arg(wrong));
        });
    }

    // Fixed for this run, so the tab bar and the pages always agree.
    m_onlineAvailable = m_forceOnline || !onlineServer().isEmpty();

    m_theme = std::make_unique<ThemeManager>(&m_settings->appearance);
    connect(m_theme.get(), &ThemeManager::settingsEdited, this, &AppContext::settingsEdited);
    m_theme->apply();

    m_backups = std::make_unique<BackupManager>(Paths::backupIndexFile(), backupDir());
    m_engine = std::make_unique<ApplyEngine>(m_backups.get(), Paths::journalDir());

    m_presets = std::make_unique<PresetStore>(Paths::presetsFile());
    QString presetErr;
    if (!m_presets->load(&presetErr))
        QTimer::singleShot(1200, this, [this, presetErr] { notify(ToastType::Error, QStringLiteral("Presets could not be loaded"), presetErr); });

    // Online features are optional. Nothing here touches the network: a remembered sign-in is only
    // read from Windows Credential Manager, and the first request happens when the user opens the
    // Community tab or a sync runs (only for people who signed in).
    m_online = std::make_unique<online::OnlineSession>(Paths::dataDir());
    if (Paths::hasDataDirOverride()) // a separate data folder (--data-dir) is a separate profile: own sign-in
        m_online->setCredentialNamespace(QStringLiteral("R6 STUDIO/online/profile-") +
                                         QString::fromLatin1(QCryptographicHash::hash(Paths::dataDir().toLower().toUtf8(), QCryptographicHash::Sha256).toHex().left(12)));
    m_online->setServer(onlineServer());
    m_sync = std::make_unique<online::LibrarySync>(*m_online, *m_presets, QDir(Paths::dataDir()).filePath(QStringLiteral("online-sync.json")));
    m_sync->setLocalStoreHealthy(presetErr.isEmpty());
    m_sync->setLocalChangedHandler([this] { presetsEdited(); });
    m_syncTimer = new QTimer(this);
    m_syncTimer->setSingleShot(true);
    connect(m_syncTimer, &QTimer::timeout, this, [this] {
        if (m_online->signedIn() && m_settings->onlineAutoSync)
            m_sync->sync();
    });
    connect(this, &AppContext::presetsChanged, this, [this] {
        if (!m_sync->applying())
            scheduleSync();
    });
    connect(m_online.get(), &online::OnlineSession::stateChanged, this, [this] {
        if (m_online->signedIn())
            scheduleSync(1500);
    });
    connect(m_online.get(), &online::OnlineSession::signedOutRemotely, this, [this](const QString &msg) {
        notify(ToastType::Warning, QStringLiteral("Signed out of R6 STUDIO online"), msg);
    });
    if (m_online->signedIn())
        scheduleSync(10000); // after startup settles; failures are shown on the Community tab only
    m_updates = std::make_unique<online::UpdateManager>(*m_online, Paths::dataDir());
    m_updates->setServer(online::UpdateManager::builtInServer());
    // Reads what it got last time; the network is first used in startupFinished().
    m_appClient = std::make_unique<online::AppClient>(*m_online, QUrl(onlineServer().isEmpty() ? online::UpdateManager::builtInServer() : onlineServer()), Paths::dataDir());
    connect(m_appClient.get(), &online::AppClient::contentChanged, this, [this] {
        reloadPros();
        Q_EMIT newsChanged();
    });

    // Same here: the names it already knows, no network yet.
    m_accountNames = std::make_unique<online::AccountNames>(*m_online, QUrl(QStringLiteral("https://fatassboa.com")), Paths::dataDir());
    connect(m_accountNames.get(), &online::AccountNames::found, this, &AppContext::accountNamesFound);

    m_pros = std::make_unique<ProDatabase>();
    reloadPros();
}

void AppContext::startupFinished()
{
    if (m_backgroundUpdates) // not in screenshot and benchmark runs
        QTimer::singleShot(3000, this, [this] {
            m_appClient->start(m_settings->shareUse);
            m_startupDone = true;
            findAccountNames();
        });
    // Confirm a freshly installed update only after the app has been up for a while, so a version
    // that crashes during startup is never marked as working (the launcher then rolls it back).
    QTimer::singleShot(8000, this, [this] {
        bool warning = false;
        const QString note = m_updates->confirmStartup(&warning);
        if (!note.isEmpty())
            notify(warning ? ToastType::Warning : ToastType::Success, warning ? QStringLiteral("Update undone") : QStringLiteral("Done"), note);
        if (!m_backgroundUpdates || !m_updates->configured())
            return;
        // Errors stay quiet here; they only show on the Updates page.
        connect(m_updates.get(), &online::UpdateManager::backgroundFinished, this, [this](bool installed) {
            if (installed)
                notify(ToastType::Success, QStringLiteral("New version ready"), QStringLiteral("It starts the next time you open the app."));
            else
                notify(ToastType::Info, QStringLiteral("There is a new version"), QStringLiteral("See Updates."));
        });
        auto look = [this] {
            if (m_settings->updateAutoCheck)
                m_updates->updateInBackground();
        };
        auto *timer = new QTimer(this); // for copies that stay open for days
        connect(timer, &QTimer::timeout, this, look);
        timer->start(std::chrono::hours(4));
        look();
    });
}

void AppContext::updateChosen(bool earlierVersion)
{
    if (earlierVersion) {
        m_settings->updatesHeldBack = m_settings->updatesHeldBack || m_settings->updateAutoCheck;
        m_settings->updateAutoCheck = false;
    } else if (m_settings->updatesHeldBack) {
        m_settings->updatesHeldBack = false;
        m_settings->updateAutoCheck = true;
    }
    saveNow(); // the app restarts next
}

const online::News *AppContext::news() const
{
    const auto &news = m_appClient->content().news;
    return news && news->id != m_settings->closedNews ? &*news : nullptr;
}

void AppContext::closeNews()
{
    if (const online::News *n = news()) {
        m_settings->closedNews = n->id;
        settingsEdited();
        Q_EMIT newsChanged();
    }
}

void AppContext::setShareUse(bool on)
{
    m_settings->shareUse = on;
    settingsEdited();
    m_appClient->setSharing(on);
}

QString AppContext::onlineServer() const
{
    return m_settings->onlineServer.isEmpty() ? QStringLiteral(R6_DEFAULT_API_URL) : m_settings->onlineServer;
}

bool AppContext::setOnlineServer(const QString &address, QString *error)
{
    if (!m_online->setServer(address.trimmed().isEmpty() ? QStringLiteral(R6_DEFAULT_API_URL) : address, error))
        return false;
    m_settings->onlineServer = address.trimmed().isEmpty() ? QString() : m_online->server().toString();
    settingsEdited();
    return true;
}

void AppContext::scheduleSync(int delayMs)
{
    if (m_syncTimer && m_online->signedIn() && m_settings->onlineAutoSync)
        m_syncTimer->start(delayMs);
}

void AppContext::reloadPros()
{
    m_pros->load(QStringLiteral(":/data/pro_players/pro_players.json"), {Paths::bundledProDbDir()}, Paths::userProDbFile());
    m_pros->loadFolders({{Paths::bundledDataDir(QStringLiteral("creators")), profilecat::Creator},
                         {Paths::userProfilesDir(QStringLiteral("players")), profilecat::Custom, true},
                         {Paths::userProfilesDir(QStringLiteral("friends")), profilecat::Custom, true}, // what older versions added
                         {Paths::bundledDataDir(QStringLiteral("recommended")), profilecat::Recommended},
                         {Paths::userProfilesDir(QStringLiteral("recommended")), profilecat::Recommended, true}},
                        Paths::profileOverridesFile());
    m_pros->applyRemote(m_appClient->content().hidden, m_appClient->content().players);
    // Someone who moved to another group keeps their star.
    for (const ProPlayer &p : m_pros->players())
        for (const QString &old : p.was)
            if (m_settings->favoritePros.removeAll(old) && !m_settings->favoritePros.contains(p.id)) {
                m_settings->favoritePros << p.id;
                settingsEdited();
            }
    Q_EMIT prosChanged();
}

void AppContext::settingsEdited() { m_saveTimer->start(); }

void AppContext::saveNow()
{
    m_saveTimer->stop();
    QString err;
    if (!m_settings->save(&err))
        qWarning("Could not save settings: %s", qPrintable(err));
}

QString AppContext::backupDir() const
{
    return m_settings->backupDir.isEmpty() ? Paths::defaultBackupDir() : m_settings->backupDir;
}

void AppContext::setBackupDir(const QString &dir)
{
    m_settings->backupDir = fileutil::samePath(dir, Paths::defaultBackupDir()) ? QString() : dir;
    m_backups->setBackupDir(backupDir());
    settingsEdited();
}

// ------------------------------------------------------------------ discovery

void AppContext::rescan()
{
    if (m_scanning) {
        m_rescanQueued = true;
        return;
    }
    m_scanning = true;
    Q_EMIT scanningChanged(true);
    const QStringList manualDirs = m_settings->manualConfigDirs;
    const QString manualGame = m_settings->manualGameDir;
    const bool autoDetect = m_settings->autoDetectGame;

    using Result = QPair<DiscoveryResult, QList<GameInstall>>;
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        const Result r = watcher->result();
        watcher->deleteLater();
        m_discovery = r.first;
        m_games = r.second;
        m_scanning = false;
        // Forget selections of files that no longer exist.
        if (!m_settings->primaryTarget.isEmpty() && !QFileInfo::exists(m_settings->primaryTarget))
            m_settings->primaryTarget.clear();
        // First run: seed the active profile from the game's own file so the dashboard shows real values.
        const SensitivityProfile &cur = m_settings->activeProfile;
        if (!cur.horizontal && !cur.multiplier && !cur.dpi) {
            if (const auto primary = primaryTarget()) {
                if (const auto doc = IniDocument::load(primary->filePath, nullptr)) {
                    SensitivityProfile fromGame = SensitivityProfile::fromIni(*doc);
                    if (!fromGame.dpi)
                        fromGame.dpi = m_settings->mouseDpi; // never stored in GameSettings.ini
                    if (fromGame.horizontal || fromGame.multiplier) {
                        m_settings->activeProfile = fromGame;
                        m_settings->activeProfileName = QStringLiteral("Read from %1").arg(accountName(*primary));
                        settingsEdited();
                        Q_EMIT profileChanged();
                    }
                }
            }
        }
        Q_EMIT scanningChanged(false);
        Q_EMIT discoveryChanged();
        findAccountNames();
        if (m_rescanQueued) {
            m_rescanQueued = false;
            rescan();
        }
    });
    watcher->setFuture(QtConcurrent::run([manualDirs, manualGame, autoDetect]() -> Result {
        DiscoveryResult d = ConfigDiscovery::discover(manualDirs);
        QList<GameInstall> games;
        if (autoDetect) {
            games = GameDetector::detect(manualGame);
        } else if (!manualGame.isEmpty() && !ConfigDiscovery::isSettingsFolder(manualGame)) {
            QString exe;
            GameDetector::looksLikeGameFolder(manualGame, &exe);
            games.append({manualGame, QStringLiteral("Manual"), exe});
        }
        return {d, games};
    }));
}

QStringList AppContext::protectedDirs() const
{
    // Game installations are never written. The manual game folder stays protected as well; if it is
    // not an actual installation, IniValidator still allows validated Siege settings files inside it.
    QStringList dirs;
    for (const GameInstall &g : m_games)
        dirs << g.path;
    if (!m_settings->manualGameDir.isEmpty())
        dirs << m_settings->manualGameDir;
    return dirs;
}

QList<ConfigTarget> AppContext::selectedTargets() const
{
    QList<ConfigTarget> out;
    for (const ConfigTarget &t : m_discovery.targets)
        if (isSelected(t.filePath) && !t.cloudOnly) // online-only OneDrive files cannot be written
            out.append(t);
    return out;
}

bool AppContext::isSelected(const QString &path) const
{
    for (const QString &d : m_settings->deselectedTargets)
        if (fileutil::samePath(d, path))
            return false;
    return true;
}

void AppContext::setSelected(const QString &path, bool selected)
{
    for (int i = m_settings->deselectedTargets.size() - 1; i >= 0; --i)
        if (fileutil::samePath(m_settings->deselectedTargets[i], path))
            m_settings->deselectedTargets.removeAt(i);
    if (!selected)
        m_settings->deselectedTargets << path;
    settingsEdited();
}

std::optional<ConfigTarget> AppContext::primaryTarget() const
{
    for (const ConfigTarget &t : m_discovery.targets)
        if (!t.cloudOnly && !m_settings->primaryTarget.isEmpty() && fileutil::samePath(t.filePath, m_settings->primaryTarget))
            return t;
    // Default: the most recently modified local file (the account played last).
    std::optional<ConfigTarget> best;
    for (const ConfigTarget &t : m_discovery.targets)
        if (!t.cloudOnly && (!best || t.modified > best->modified))
            best = t;
    return best;
}

QList<ConfigTarget> AppContext::targetsMainFirst() const
{
    QList<ConfigTarget> list = m_discovery.targets;
    if (const auto main = primaryTarget())
        std::stable_partition(list.begin(), list.end(), [&](const ConfigTarget &t) { return fileutil::samePath(t.filePath, main->filePath); });
    return list;
}

void AppContext::setPrimaryTarget(const QString &path)
{
    m_settings->primaryTarget = path;
    settingsEdited();
    Q_EMIT discoveryChanged();
}

QString AppContext::accountName(const ConfigTarget &t) const { return accountName(t.filePath); }

QString AppContext::accountName(const QString &filePath) const
{
    const QString path = fileutil::normalizedPath(filePath);
    if (const QString given = m_settings->accountNames.value(path); !given.isEmpty())
        return given;
    if (const QString found = m_accountNames->name(QFileInfo(QFileInfo(filePath).absolutePath()).fileName()); !found.isEmpty())
        return found;
    return numberedName(filePath);
}

QString AppContext::numberedName(const QString &filePath) const
{
    const QString path = fileutil::normalizedPath(filePath);
    // Numbered by path, not by date, so the numbers stay the same after a file changes.
    QStringList all;
    for (const ConfigTarget &t : m_discovery.targets)
        all << fileutil::normalizedPath(t.filePath);
    all.sort();
    const int i = int(all.indexOf(path));
    return i >= 0 ? QStringLiteral("Account %1").arg(i + 1) : QFileInfo(QFileInfo(filePath).absolutePath()).fileName();
}

void AppContext::setAccountName(const QString &filePath, const QString &name)
{
    const QString path = fileutil::normalizedPath(filePath);
    if (name.trimmed() == accountName(filePath))
        return; // not a name of their own, so a new name in Siege still shows up
    if (name.trimmed().isEmpty())
        m_settings->accountNames.remove(path);
    else
        m_settings->accountNames.insert(path, name.trimmed().left(40));
    settingsEdited();
    Q_EMIT discoveryChanged();
}

void AppContext::setFindAccountNames(bool on)
{
    m_settings->findAccountNames = on;
    settingsEdited();
    if (!on)
        m_accountNames->stop();
    findAccountNames();
}

void AppContext::findAccountNames()
{
    if (!m_startupDone || !m_settings->findAccountNames)
        return;
    QStringList ids;
    for (const ConfigTarget &t : m_discovery.targets)
        ids << t.accountId;
    m_accountNames->lookUp(ids);
}

void AppContext::accountNamesFound(const QHash<QString, QString> &names)
{
    // "Read from Account 7" was written down before the name was known (or was a former name).
    QString &label = m_settings->activeProfileName;
    for (const ConfigTarget &t : m_discovery.targets) {
        const auto old = names.constFind(t.accountId.toLower());
        if (old == names.cend())
            continue;
        const QString before = QStringLiteral("Read from %1").arg(old->isEmpty() ? numberedName(t.filePath) : *old);
        if (label != before && !label.startsWith(before + QStringLiteral(" on ")))
            continue;
        label.replace(0, before.size(), QStringLiteral("Read from %1").arg(accountName(t)));
        settingsEdited();
        Q_EMIT profileChanged();
        break;
    }
    Q_EMIT discoveryChanged();
}

void AppContext::addManualConfigDir(const QString &dir)
{
    const QString clean = QDir::cleanPath(dir);
    for (const QString &d : m_settings->manualConfigDirs)
        if (fileutil::samePath(d, clean))
            return;
    m_settings->manualConfigDirs << clean;
    settingsEdited();
    rescan();
}

void AppContext::removeManualConfigDir(const QString &dir)
{
    for (int i = m_settings->manualConfigDirs.size() - 1; i >= 0; --i)
        if (fileutil::samePath(m_settings->manualConfigDirs[i], dir))
            m_settings->manualConfigDirs.removeAt(i);
    settingsEdited();
    rescan();
}

void AppContext::setManualGameDir(const QString &dir)
{
    m_settings->manualGameDir = dir.isEmpty() ? QString() : QDir::cleanPath(dir);
    settingsEdited();
    rescan();
}

// ------------------------------------------------------------------ profile & data

void AppContext::setActiveProfile(const SensitivityProfile &p, const QString &name)
{
    m_settings->activeProfile = p;
    if (!name.isEmpty())
        m_settings->activeProfileName = name;
    settingsEdited();
    Q_EMIT profileChanged();
}

QString AppContext::fileInUse(const QStringList &filePaths) const
{
    const QList<IniValue> wanted = activeProfile().toIniValues(true);
    if (wanted.isEmpty())
        return {};
    for (const QString &path : filePaths) {
        const auto doc = IniDocument::load(path, nullptr);
        if (!doc)
            continue;
        const auto changes = IniDiff::changes(*doc, wanted);
        if (std::all_of(changes.begin(), changes.end(), [](const ChangeEntry &c) { return c.kind == ChangeEntry::Kind::Unchanged; }))
            return path;
    }
    return {};
}

bool AppContext::useSensitivityFrom(const QString &filePath, QString *error)
{
    const auto doc = IniDocument::load(filePath, error);
    if (!doc)
        return false;
    SensitivityProfile fromFile = SensitivityProfile::fromIni(*doc);
    if (!fromFile.horizontal && !fromFile.multiplier) {
        if (error)
            *error = QStringLiteral("There is no sensitivity in that file.");
        return false;
    }
    fromFile.dpi = activeProfile().dpi ? activeProfile().dpi : mouseDpi();
    if (!ScreenSettings::fromIni(*doc).aspect) // an old file without that setting
        fromFile.aspectRatio = activeProfile().aspectRatio;
    setActiveProfile(fromFile, QStringLiteral("Read from %1 on %2").arg(accountName(filePath), QDateTime::currentDateTime().toString(QStringLiteral("d MMM 'at' HH:mm"))));
    return true;
}

void AppContext::setWaitingChange(const QString &label)
{
    if (m_waitingLabel == label)
        return;
    m_waitingLabel = label;
    Q_EMIT waitingChanged();
}

void AppContext::setMouseDpi(int dpi)
{
    if (dpi < 50 || dpi > 64000 || m_settings->mouseDpi == dpi)
        return;
    const std::optional<int> previous = m_settings->mouseDpi;
    m_settings->mouseDpi = dpi;
    SensitivityProfile &active = m_settings->activeProfile;
    if (!active.dpi || (previous && active.dpi == previous)) {
        active.dpi = dpi;
        Q_EMIT profileChanged();
    }
    settingsEdited();
}

bool AppContext::isFavoritePro(const QString &id) const { return m_settings->favoritePros.contains(id); }

void AppContext::setFavoritePro(const QString &id, bool fav)
{
    m_settings->favoritePros.removeAll(id);
    if (fav)
        m_settings->favoritePros << id;
    settingsEdited();
    Q_EMIT favoritesChanged();
}

void AppContext::addHistory(const HistoryEntry &e)
{
    m_settings->addHistory(e);
    settingsEdited();
    Q_EMIT historyChanged();
}

void AppContext::recordImport(const QString &path, const QString &kind)
{
    m_settings->addRecentImport(path, kind);
    settingsEdited();
    Q_EMIT recentChanged();
}

QString AppContext::exportDir() const
{
    if (!m_settings->exportDir.isEmpty() && QDir(m_settings->exportDir).exists())
        return m_settings->exportDir;
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

void AppContext::rememberExportDir(const QString &filePath)
{
    m_settings->exportDir = QFileInfo(filePath).absolutePath();
    settingsEdited();
}

// ------------------------------------------------------------------ notifications & navigation

void AppContext::notify(ToastType type, const QString &title, const QString &message)
{
    Q_EMIT notified(static_cast<int>(type), title, message);
}

void AppContext::navigate(int tab) { Q_EMIT navigateRequested(tab); }

void AppContext::loadIntoCalculator(const SensitivityProfile &p, const QString &label)
{
    Q_EMIT navigateRequested(TabSensitivity);
    Q_EMIT calculatorLoadRequested(p, label);
}

void AppContext::openIniImport(const QString &path)
{
    Q_EMIT navigateRequested(TabIni);
    Q_EMIT iniSubTabRequested(0);
    Q_EMIT iniImportRequested(path);
}

void AppContext::showSensitivitySubTab(int index)
{
    Q_EMIT navigateRequested(TabSensitivity);
    Q_EMIT sensitivitySubTabRequested(index);
}

void AppContext::showIniSubTab(int index)
{
    Q_EMIT navigateRequested(TabIni);
    Q_EMIT iniSubTabRequested(index);
}

} // namespace r6
