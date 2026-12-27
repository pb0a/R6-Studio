#pragma once

#include "core/sensitivity/SensitivityProfile.h"

#include <QDate>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <optional>

namespace r6 {

namespace profilecat {
inline const QString Pro = QStringLiteral("pro");
inline const QString Creator = QStringLiteral("creator");
inline const QString Community = QStringLiteral("community");
inline const QString Custom = QStringLiteral("custom");
inline const QString Recommended = QStringLiteral("recommended");
QString label(const QString &category);
} // namespace profilecat

struct ProPlayer
{
    QString id;
    QString name;
    QString team;
    QString country;
    QString region;
    QString category = profilecat::Pro; ///< pro, creator, community, custom, recommended
    QString description;
    SensitivityProfile settings;
    QString resolution;
    std::optional<int> pollingRate;
    std::optional<int> windowsSensitivity;
    QString verification; ///< "sourced", "unverified", "community" or "recommended"
    QString sourceName;
    QString sourceUrl;
    QString retrieved;    ///< date the source was read (ISO)
    QDate lastVerified;
    QString notes;
    QList<IniValue> game;   ///< settings besides the ones above: controller sliders, or the rest of their whole file
    QString asOf;           ///< when the values were published: "2026-10-26" or only "2026-10"
    QString alsoPro;        ///< id of the same person's entry among the pros
    QStringList was;        ///< ids this entry had in earlier versions, so that stars stay
    bool userAdded = false; ///< stored in the user's community file (editable)
    QString filePath;       ///< file this profile was loaded from (folder-based profiles)
    bool deletable = false; ///< user-local profile file that may be removed

    bool isSourced() const { return verification == QLatin1String("sourced"); }
    /// Everybody else's settings are read-only; only what the user added can be changed.
    bool canEdit() const { return userAdded || deletable; }
    bool usesController() const { return !settings.horizontal && !game.isEmpty(); }
    /// Everything it puts in the game.
    QList<IniValue> iniValues() const { return settings.toIniValues(true) + game; }
    std::optional<double> cmPer360() const;
    /// False when the listed DPI, sensitivity and multiplier give a cm/360 outside 5-150 cm,
    /// which means one of the published values is almost certainly wrong.
    bool plausible() const;
    QJsonObject toJson() const;
    static ProPlayer fromJson(const QJsonObject &o);
    static QString verificationLabel(const QString &v);
};

/// Edits a user made to a profile they added from a file (name, description, DPI), stored
/// separately so that the file itself never changes.
struct ProfileOverride
{
    QString name;
    QString description;
    std::optional<int> dpi;
};

/// Profile library: professional players, content creators, community / custom entries and the
/// developer's recommended configurations.
///
/// Sources (all optional, all plain files, so new profiles never need a rebuild):
///  - pro database: embedded JSON + data/pro_players/*.json next to the executable;
///  - community / custom: the user's community_players.json;
///  - content creators: data/creators next to the executable (shipped);
///  - recommended: data/recommended (shipped) plus profiles/recommended in the user's data folder;
///  - players the user added from a file: profiles/players (and profiles/friends from older versions).
///    Each folder accepts *.ini, *.cfg, *.txt (parsed for sensitivity values) and *.json
///    (R6 STUDIO profile/database format). "<name>.meta.json" next to an INI/TXT file adds
///    a display name, description, DPI and source.
class ProDatabase
{
public:
    /// Loads the pro database and community file. `extraDirs` are scanned for *.json.
    void load(const QString &embeddedPath, const QStringList &extraDirs, const QString &userFile);
    struct Folder
    {
        QString path;
        QString category;
        bool own = false; ///< the user's own folder: its profiles can be deleted
    };
    /// Loads the profile folders and applies user overrides.
    void loadFolders(const QList<Folder> &folders, const QString &overridesFile);

    /// The maker's changes without an app update: takes out players that came with the app and adds
    /// others. Goes last, after loadFolders(). What the user added is never touched.
    void applyRemote(const QStringList &hidden, const QList<ProPlayer> &added);

    const QList<ProPlayer> &players() const { return m_players; }
    const QList<ProPlayer> &recommended() const { return m_recommended; }
    const ProPlayer *find(const QString &id) const;
    int count(const QString &category) const;
    QStringList teams() const;
    QStringList regions() const;
    QStringList loadErrors() const { return m_errors; }

    /// Community / custom entries created in the app (stored in the community file).
    bool addOrUpdateCommunity(ProPlayer p, QString *error);
    bool removeCommunity(const QString &id, QString *error);
    /// Imports players from a JSON file into the community file. Returns number imported.
    int importFile(const QString &path, QString *error);
    static bool exportPlayers(const QList<ProPlayer> &players, const QString &path, QString *error);

    /// Parses one profile file (INI/CFG/TXT/JSON, with optional .meta.json sidecar).
    static QList<ProPlayer> parseProfileFile(const QString &path, const QString &category, QString *error);
    /// Copies a configuration into one of the user's own folders as an R6 STUDIO profile.
    std::optional<ProPlayer> addProfileFromFile(const QString &sourcePath, const QString &category, const QString &name,
                                                const QString &description, std::optional<int> dpi, const QString &userDir, QString *error);
    /// Removes a profile file from one of the user's own folders.
    bool removeProfileFile(const QString &id, QString *error);
    /// Saves an edit (name, description, DPI) of a profile the user added, without touching its file.
    bool setOverride(const QString &id, const ProfileOverride &o, QString *error);

private:
    int parseFile(const QString &path, bool userFile, QList<ProPlayer> &into, QString *error) const;
    bool saveUser(QString *error) const;
    void applyOverrides(ProPlayer &p) const;
    QList<ProPlayer> m_players;
    QList<ProPlayer> m_recommended;
    QString m_userFile;
    QString m_overridesFile;
    QMap<QString, ProfileOverride> m_overrides;
    QStringList m_errors;
};

} // namespace r6
