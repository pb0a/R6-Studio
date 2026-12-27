#pragma once

#include "core/ini/IniDocument.h"
#include "core/ini/SiegeKeys.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <optional>

namespace r6 {

struct DiffEntry
{
    enum class Kind { Same, Changed, OnlyA, OnlyB };
    QString section;
    QString key;
    std::optional<QString> a;
    std::optional<QString> b;
    Kind kind = Kind::Same;
    Category category = Category::Other;
};

/// A single planned modification of a target file.
struct ChangeEntry
{
    enum class Kind { Modified, Added, Unchanged };
    QString section;
    QString key;
    std::optional<QString> oldValue;
    QString newValue;
    Kind kind = Kind::Unchanged;
    Category category = Category::Other;
    bool skipped = false; ///< not applied (key missing from the target and "only existing keys" is on)
    QString id() const { return section.toLower() + QLatin1Char('/') + key.toLower(); }
};

/// A key/value to write (used by "apply sensitivity to INI").
struct IniValue
{
    QString section;
    QString key;
    QString value;
};

/// {"INPUT/YawSensitivity": "40"}; reading leaves out anything that could not be one line of a settings file.
QJsonObject iniValuesToJson(const QList<IniValue> &values);
QList<IniValue> iniValuesFromJson(const QJsonObject &o);

class IniDiff
{
public:
    /// Full comparison of two documents (first occurrence of each key wins).
    static QList<DiffEntry> compare(const IniDocument &a, const IniDocument &b, bool includeSame = false);

    /// What would change in `target` if every value of `source` were written into it.
    static QList<ChangeEntry> changes(const IniDocument &target, const QList<IniValue> &values);
    static QList<IniValue> valuesOf(const IniDocument &source);

    static QString kindName(DiffEntry::Kind k);
    static QString kindName(ChangeEntry::Kind k);
};

} // namespace r6
