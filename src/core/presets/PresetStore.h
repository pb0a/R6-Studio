#pragma once

#include "core/sensitivity/SensitivityProfile.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace r6 {

struct Preset
{
    QString id;
    QString name;
    QString description;
    QString category;
    QStringList tags;
    bool favorite = false;
    QDateTime created;
    QDateTime modified;
    QDateTime lastUsed;
    QString origin; ///< "manual", "import", "generator", "pro:<id>", "multiplier"
    SensitivityProfile settings;
    QList<IniValue> game;   ///< everything else from a settings file it was made from (graphics, sound, controls)

    /// All it puts in the game: `settings`, then the rest of `game`.
    QList<IniValue> iniValues() const;

    QJsonObject toJson() const;
    static Preset fromJson(const QJsonObject &o);
};

/// User sensitivity presets, saved to presets.json in the data folder after every change.
class PresetStore
{
public:
    explicit PresetStore(QString file);

    bool load(QString *error = nullptr);
    bool save(QString *error = nullptr) const;

    const QList<Preset> &presets() const { return m_presets; }
    const Preset *find(const QString &id) const;
    Preset add(Preset p);
    bool update(const Preset &p);
    /// Adds or replaces a preset keeping its id (library sync: the same preset has the same id on
    /// every device). Created/last-used dates of an existing preset are kept.
    bool putSynced(Preset p);
    bool remove(const QString &id);
    std::optional<Preset> duplicate(const QString &id);
    void markUsed(const QString &id);
    void setFavorite(const QString &id, bool favorite);

    QStringList categories() const;
    QStringList allTags() const;
    QList<Preset> recent(int count) const;
    QString uniqueName(const QString &base) const;

    static bool exportPresets(const QList<Preset> &presets, const QString &path, QString *error);
    QString lastError() const { return m_lastError; }

private:
    QString m_file;
    QList<Preset> m_presets;
    mutable QString m_lastError;
};

} // namespace r6
