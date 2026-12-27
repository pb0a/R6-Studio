#pragma once

#include "core/ini/IniDocument.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace r6 {

struct ValidationIssue
{
    enum class Severity { Info, Warning, Error };
    Severity severity = Severity::Info;
    QString message;
    int line = -1; ///< 0-based, -1 if not line specific
};

struct ValidationReport
{
    QList<ValidationIssue> issues;
    int sectionCount = 0;
    int keyCount = 0;
    int recognizedKeys = 0; ///< keys that match the verified Siege key list
    bool looksLikeSiege = false;

    bool ok() const;
    int count(ValidationIssue::Severity s) const;
    QString summary() const;
};

/// Validates documents before R6 STUDIO uses or modifies them.
class IniValidator
{
public:
    /// Checks an INI the user wants to import / apply to other files.
    static ValidationReport validateImport(const IniDocument &doc);

    /// Checks an existing Siege configuration file before it is modified.
    static ValidationReport validateTarget(const IniDocument &doc, const QString &path);

    /// Checks a single value against the verified key rules. Empty string = valid.
    static QString checkValue(const QString &key, const QString &value, bool *isError = nullptr);

    /// Path safety rules for files R6 STUDIO is allowed to write.
    /// Only regular files named GameSettings.ini, not links, never inside a game installation.
    /// Inside a protected folder that is not an actual installation, only validated settings files
    /// (see isValidatedSettingsFile) are allowed.
    static bool isSafeTargetPath(const QString &path, const QStringList &protectedDirs, QString *reason);
    /// A Siege settings file of a player profile: "...\My Games\Rainbow Six - Siege\<profile>\GameSettings.ini"
    /// whose content is a Siege configuration (has [INPUT] and known Siege settings).
    static bool isValidatedSettingsFile(const QString &path);

private:
    static void checkCommon(const IniDocument &doc, ValidationReport &r);
};

} // namespace r6
