#pragma once

#include "core/appearance/Theme.h"
#include "core/sensitivity/SensitivityProfile.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace r6 {

struct RecentImport
{
    QString path;
    QDateTime when;
    QString kind; ///< "INI", "Preset"
};

struct HistoryEntry
{
    QDateTime when;
    QString summary;
    SensitivityProfile original;
    SensitivityProfile result;
    double percent = 0;
};

/// All user preferences, persisted as settings.json in the data folder.
/// Unknown keys from newer versions are preserved when saving.
class AppSettings
{
public:
    explicit AppSettings(QString file);

    bool load(QString *error = nullptr);
    bool save(QString *error = nullptr) const;
    /// Resets preferences only. Presets, backups, pro data and history are separate and untouched.
    void resetPreferences();

    // General / startup
    int startTab = 0;
    bool rememberLastTab = true;
    int lastTab = 0;
    bool startMaximized = false;
    bool rescanOnStartup = true;
    bool showTooltips = true;
    int toastSeconds = 4;
    bool confirmPresetDelete = true;

    // Game & configs
    bool autoDetectGame = true;
    QString manualGameDir;
    QStringList manualConfigDirs;
    QStringList deselectedTargets; ///< files excluded from "Apply to All" by default
    QString primaryTarget;         ///< file used for previews / dashboard
    QMap<QString, QString> accountNames; ///< names the user gave to accounts, by normalised file path

    // Backups
    QString backupDir; ///< empty = default
    int maxBackupsPerFile = 0; ///< 0 = keep all

    // Import / export
    QString exportDir;
    QString copyFormat = QStringLiteral("ini"); ///< ini | text
    QString exportFormat = QStringLiteral("json"); ///< json | ini | txt

    // Data
    AppearanceSettings appearance;
    SensitivityProfile activeProfile;
    QString activeProfileName = QStringLiteral("My settings");
    /// The user's mouse DPI. GameSettings.ini never stores DPI, so it is remembered here once
    /// entered and used wherever a loaded configuration has no DPI. User data: survives a reset.
    std::optional<int> mouseDpi;
    QStringList favoritePros;
    QList<RecentImport> recentImports;
    QList<HistoryEntry> history;
    QByteArray windowGeometry;

    // Online (Community tab). Nothing here is secret: sign-in tokens live in Windows Credential Manager.
    QString onlineServer;       ///< API address; empty = the address built into this version (if any)
    bool onlineAutoSync = true; ///< sync presets automatically while signed in
    bool updateAutoCheck = true; ///< install signed updates in the background (only when this build has an update server)

    /// Tells the maker that this copy is open (see online::AppClient).
    bool shareUse = true;
    /// Asks the maker's site for the names of the accounts (see online::AccountNames).
    bool findAccountNames = true;
    QString closedNews; ///< id of the line on Home that the user closed

    /// Automatic updates are off only because the user went back to an earlier version.
    bool updatesHeldBack = false;

    void addRecentImport(const QString &path, const QString &kind);
    void addHistory(const HistoryEntry &e);
    QString file() const { return m_file; }

private:
    QString m_file;
    QJsonObject m_raw; ///< everything that was in the file, so unknown keys survive
};

} // namespace r6
