#pragma once

#include "core/backup/BackupManager.h"
#include "core/file_manager/ConfigDiscovery.h"
#include "core/file_manager/GameDetector.h"
#include "core/ini/ApplyEngine.h"
#include "core/presets/PresetStore.h"
#include "core/pro_settings/ProDatabase.h"
#include "core/settings/AppSettings.h"
#include "ui/widgets/Toast.h"

#include <QHash>
#include <QObject>
#include <QStringList>
#include <memory>
#include <optional>

class QTimer;

namespace r6 {

class ThemeManager;
namespace online {
class OnlineSession;
class LibrarySync;
class UpdateManager;
class AppClient;
class AccountNames;
struct News;
} // namespace online

enum Tab { TabHome = 0, TabIni, TabSensitivity, TabPro, TabPresets, TabAppearance, TabSettings, TabUpdates, TabAbout, TabCommunity, TabBuys, TabCount };

/// Owns every service and carries cross-page requests (navigation, "load into
/// calculator", notifications). Pages talk to each other only through here.
class AppContext : public QObject
{
    Q_OBJECT
public:
    explicit AppContext(QObject *parent = nullptr);
    ~AppContext() override;

    /// Loads settings, presets, pro database and backups; applies the theme.
    void initialize();

    AppSettings &settings() { return *m_settings; }
    void settingsEdited();
    void saveNow();
    ThemeManager &theme() { return *m_theme; }
    BackupManager &backups() { return *m_backups; }
    ApplyEngine &engine() { return *m_engine; }
    PresetStore &presets() { return *m_presets; }
    ProDatabase &pros() { return *m_pros; }
    void reloadPros();
    QString backupDir() const;
    void setBackupDir(const QString &dir);

    // ---- discovery
    void rescan();
    bool scanning() const { return m_scanning; }
    const DiscoveryResult &discovery() const { return m_discovery; }
    const QList<GameInstall> &games() const { return m_games; }
    QStringList protectedDirs() const;
    QList<ConfigTarget> targets() const { return m_discovery.targets; }
    /// Every account with the main one first, for lists on screen.
    QList<ConfigTarget> targetsMainFirst() const;
    QList<ConfigTarget> selectedTargets() const;
    bool isSelected(const QString &path) const;
    void setSelected(const QString &path, bool selected);
    std::optional<ConfigTarget> primaryTarget() const;
    void setPrimaryTarget(const QString &path);
    /// What to call an account on screen: the name the user gave it, else its name in
    /// Siege if that was found, else "Account 1", "Account 2"...
    QString accountName(const ConfigTarget &t) const;
    QString accountName(const QString &filePath) const;
    void setAccountName(const QString &filePath, const QString &name); ///< empty = back to the default
    void setFindAccountNames(bool on);
    void addManualConfigDir(const QString &dir);
    void removeManualConfigDir(const QString &dir);
    void setManualGameDir(const QString &dir);

    // ---- profile
    const SensitivityProfile &activeProfile() const { return m_settings->activeProfile; }
    QString activeProfileName() const { return m_settings->activeProfileName; }
    void setActiveProfile(const SensitivityProfile &p, const QString &name);
    /// The first of these files that holds exactly the active profile's sensitivity; empty if none does.
    QString fileInUse(const QStringList &filePaths) const;
    /// Makes the sensitivity in this file the active profile. The DPI is not stored there, so the one
    /// already known is kept. False if it can't be read (see error).
    bool useSensitivityFrom(const QString &filePath, QString *error = nullptr);
    /// The remembered mouse DPI (see AppSettings::mouseDpi).
    std::optional<int> mouseDpi() const { return m_settings->mouseDpi; }
    /// Remembers the mouse DPI and fills it into the active profile when that has none
    /// (or still has the previously remembered value).
    void setMouseDpi(int dpi);

    // ---- favourites / history / recent
    bool isFavoritePro(const QString &id) const;
    void setFavoritePro(const QString &id, bool fav);
    void addHistory(const HistoryEntry &e);
    void recordImport(const QString &path, const QString &kind);
    QString exportDir() const;
    void rememberExportDir(const QString &filePath);

    // ---- notifications & navigation
    void notify(ToastType type, const QString &title, const QString &message = QString());
    void navigate(int tab);
    void loadIntoCalculator(const SensitivityProfile &p, const QString &label);
    void openIniImport(const QString &path);
    void showIniSubTab(int index);
    /// Opens the Sensitivity tab on a view: 0 generator, 1 mouse multiplier, 2 how it works.
    void showSensitivitySubTab(int index);
    void presetsEdited() { Q_EMIT presetsChanged(); }

    // ---- online (optional; see the Community tab)
    online::OnlineSession &online() { return *m_online; }
    online::LibrarySync &librarySync() { return *m_sync; }
    online::UpdateManager &updates() { return *m_updates; }
    /// Called once the main window is up: confirms an installed update and checks for new ones.
    void startupFinished();
    /// The server address in use: the user's setting, else the one built into this version.
    QString onlineServer() const;
    /// Whether this copy shows its Community features. Off until a server is
    /// built in (R6_DEFAULT_API_URL) or the user already set one; --online shows them for development.
    bool onlineAvailable() const { return m_onlineAvailable; }
    /// Going back to an earlier version also turns automatic updates off (it would update straight
    /// back). They come back on by themselves once the user takes the newest version again.
    void updateChosen(bool earlierVersion);
    /// The line the maker put on Home, if any and if it wasn't closed.
    const online::News *news() const;
    void closeNews();
    void setShareUse(bool on);
    /// Screenshot and benchmark runs must not replace the program they are testing.
    void disableBackgroundUpdates() { m_backgroundUpdates = false; }
    void forceOnline() { m_forceOnline = true; } ///< call before initialize()
    bool setOnlineServer(const QString &address, QString *error);
    /// Runs a sync soon if signed in and automatic sync is on.
    void scheduleSync(int delayMs = 4000);
    void backupsEdited() { Q_EMIT backupsChanged(); }

    // ---- changes that wait until Siege closes (see applyflow)
    /// What is waiting, for example "Field of view and resolution"; empty if nothing is.
    QString waitingChange() const { return m_waitingLabel; }
    void setWaitingChange(const QString &label);
    void cancelWaitingChange() { Q_EMIT waitingCancelled(); setWaitingChange(QString()); }

Q_SIGNALS:
    void discoveryChanged();
    void scanningChanged(bool scanning);
    void profileChanged();
    void presetsChanged();
    void prosChanged();
    void newsChanged();
    void backupsChanged();
    void waitingChanged();
    void waitingCancelled();
    void recentChanged();
    void historyChanged();
    void favoritesChanged();
    void notified(int type, const QString &title, const QString &message);
    void navigateRequested(int tab);
    void calculatorLoadRequested(const r6::SensitivityProfile &profile, const QString &label);
    void iniImportRequested(const QString &path);
    void iniSubTabRequested(int index);
    void sensitivitySubTabRequested(int index);

private:
    QString numberedName(const QString &filePath) const;
    void findAccountNames();
    void accountNamesFound(const QHash<QString, QString> &before);

    std::unique_ptr<AppSettings> m_settings;
    std::unique_ptr<ThemeManager> m_theme;
    std::unique_ptr<BackupManager> m_backups;
    std::unique_ptr<ApplyEngine> m_engine;
    std::unique_ptr<PresetStore> m_presets;
    std::unique_ptr<ProDatabase> m_pros;
    std::unique_ptr<online::OnlineSession> m_online;
    std::unique_ptr<online::LibrarySync> m_sync;
    std::unique_ptr<online::UpdateManager> m_updates;
    std::unique_ptr<online::AppClient> m_appClient;
    std::unique_ptr<online::AccountNames> m_accountNames;
    bool m_startupDone = false; ///< searching for names waits for this, so it never slows the start
    QTimer *m_syncTimer = nullptr;
    DiscoveryResult m_discovery;
    QList<GameInstall> m_games;
    bool m_scanning = false;
    bool m_rescanQueued = false;
    bool m_forceOnline = false;
    bool m_onlineAvailable = false;
    bool m_backgroundUpdates = true;
    QTimer *m_saveTimer;
    QString m_waitingLabel;
};

} // namespace r6
