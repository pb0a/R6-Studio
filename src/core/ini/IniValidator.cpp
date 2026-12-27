#include "core/ini/IniValidator.h"

#include "core/file_manager/ConfigDiscovery.h"
#include "core/file_manager/GameDetector.h"
#include "core/ini/SiegeKeys.h"
#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFileInfo>

namespace r6 {

bool ValidationReport::ok() const { return count(ValidationIssue::Severity::Error) == 0; }

int ValidationReport::count(ValidationIssue::Severity s) const
{
    int n = 0;
    for (const auto &i : issues)
        n += i.severity == s;
    return n;
}

namespace {
QString counted(int n, const QString &noun) { return QStringLiteral("%1 %2%3").arg(n).arg(noun, n == 1 ? QString() : QStringLiteral("s")); }
} // namespace

QString ValidationReport::summary() const
{
    const int e = count(ValidationIssue::Severity::Error);
    const int w = count(ValidationIssue::Severity::Warning);
    if (e > 0)
        return counted(e, QStringLiteral("error")) + (w > 0 ? QStringLiteral(", ") + counted(w, QStringLiteral("warning")) : QString());
    if (w > 0)
        return QStringLiteral("Valid with %1").arg(counted(w, QStringLiteral("warning")));
    return QStringLiteral("Valid");
}

QString IniValidator::checkValue(const QString &key, const QString &value, bool *isError)
{
    if (isError)
        *isError = false;
    const KeySpec *spec = findVerifiedKey(key);
    if (!spec)
        return {};
    const QString v = value.trimmed();
    bool ok = false;
    switch (spec->kind) {
    case ValueKind::Integer: {
        const double d = v.toDouble(&ok);
        if (!ok) {
            if (isError) *isError = true;
            return QStringLiteral("%1 must be a whole number (found \"%2\").").arg(spec->key, v);
        }
        if (d < spec->minValue || (spec->maxValue > 0 && d > spec->maxValue))
            return QStringLiteral("%1 = %2 is outside the known range %3-%4.").arg(spec->key, v).arg(spec->minValue).arg(spec->maxValue);
        if (d != static_cast<long long>(d))
            return QStringLiteral("%1 = %2 is not a whole number; the game uses whole-number sliders.").arg(spec->key, v);
        return {};
    }
    case ValueKind::Decimal: {
        const double d = v.toDouble(&ok);
        if (!ok) {
            if (isError) *isError = true;
            return QStringLiteral("%1 must be a number (found \"%2\").").arg(spec->key, v);
        }
        if (d <= 0) {
            if (isError) *isError = true;
            return QStringLiteral("%1 must be greater than 0.").arg(spec->key);
        }
        if (spec->maxValue > 0) {
            if (d < spec->minValue || d > spec->maxValue)
                return QStringLiteral("%1 = %2 is outside the known range %3-%4.").arg(spec->key, v).arg(spec->minValue).arg(spec->maxValue);
            return {};
        }
        if (d > 1.0) // multipliers
            return QStringLiteral("%1 = %2 is unusually large (default is %3).").arg(spec->key, v, spec->defaultValue);
        return {};
    }
    case ValueKind::Boolean:
        if (v != QLatin1String("0") && v != QLatin1String("1")) {
            if (isError) *isError = true;
            return QStringLiteral("%1 must be 0 or 1 (found \"%2\").").arg(spec->key, v);
        }
        return {};
    case ValueKind::Text:
        return {};
    }
    return {};
}

void IniValidator::checkCommon(const IniDocument &doc, ValidationReport &r)
{
    r.sectionCount = doc.sections().size();
    r.keyCount = doc.keyCount();
    for (const auto &e : doc.entries()) {
        if (findVerifiedKey(e.key))
            ++r.recognizedKeys;
        bool isError = false;
        const QString msg = checkValue(e.key, e.value, &isError);
        if (!msg.isEmpty())
            r.issues.append({isError ? ValidationIssue::Severity::Error : ValidationIssue::Severity::Warning, msg, e.line});
    }
    r.looksLikeSiege = r.recognizedKeys > 0 || doc.sections().contains(keys::Input, Qt::CaseInsensitive);
    for (const QString &dup : doc.duplicateKeys())
        r.issues.append({ValidationIssue::Severity::Warning,
                         QStringLiteral("Key %1 appears more than once; the first occurrence is used.").arg(dup), -1});
    const int invalid = doc.invalidLineCount();
    if (invalid > 0)
        r.issues.append({ValidationIssue::Severity::Warning,
                         QStringLiteral("%1 could not be understood and will be left as is.").arg(counted(invalid, QStringLiteral("line"))), -1});
}

ValidationReport IniValidator::validateImport(const IniDocument &doc)
{
    ValidationReport r;
    checkCommon(doc, r);
    if (r.keyCount == 0)
        r.issues.prepend({ValidationIssue::Severity::Error, QStringLiteral("The file contains no settings (no key=value lines)."), -1});
    else if (r.sectionCount == 0)
        r.issues.prepend({ValidationIssue::Severity::Error, QStringLiteral("The file has no [SECTION] headers, so settings cannot be matched to GameSettings.ini."), -1});
    else if (!r.looksLikeSiege)
        r.issues.prepend({ValidationIssue::Severity::Warning,
                          QStringLiteral("No known Rainbow Six Siege settings were found. Check that this is a GameSettings.ini file."), -1});
    else
        r.issues.prepend({ValidationIssue::Severity::Info,
                          QStringLiteral("%1 in %2, %3 of them known from Siege.").arg(counted(r.keyCount, QStringLiteral("setting")), counted(r.sectionCount, QStringLiteral("section"))).arg(r.recognizedKeys), -1});
    return r;
}

ValidationReport IniValidator::validateTarget(const IniDocument &doc, const QString &path)
{
    ValidationReport r;
    checkCommon(doc, r);
    if (QFileInfo(path).fileName().compare(QStringLiteral("GameSettings.ini"), Qt::CaseInsensitive) != 0)
        r.issues.prepend({ValidationIssue::Severity::Error, QStringLiteral("Only files named GameSettings.ini can be modified."), -1});
    if (r.sectionCount == 0)
        r.issues.prepend({ValidationIssue::Severity::Error,
                          QStringLiteral("This file has no [SECTION] lines, so it does not look like a GameSettings.ini."), -1});
    else if (!r.looksLikeSiege)
        r.issues.prepend({ValidationIssue::Severity::Warning,
                          QStringLiteral("The target contains no known Siege settings."), -1});
    return r;
}

bool IniValidator::isValidatedSettingsFile(const QString &path)
{
    if (!ConfigDiscovery::isProfileSettingsFile(path))
        return false;
    QByteArray bytes;
    if (!fileutil::readAll(path, &bytes, nullptr))
        return false;
    const IniDocument doc = IniDocument::fromBytes(bytes);
    if (!doc.sections().contains(QStringLiteral("INPUT"), Qt::CaseInsensitive))
        return false;
    return validateTarget(doc, path).looksLikeSiege;
}

bool IniValidator::isSafeTargetPath(const QString &path, const QStringList &protectedDirs, QString *reason)
{
    auto fail = [&](const QString &why) {
        if (reason)
            *reason = why;
        return false;
    };
    QFileInfo info(path);
    if (!info.isAbsolute())
        return fail(QStringLiteral("Path is not absolute."));
    if (!info.exists())
        return fail(QStringLiteral("File no longer exists."));
    if (info.isSymLink() || info.isJunction() || info.isShortcut())
        return fail(QStringLiteral("File is a link; refusing to follow it."));
    if (!info.isFile())
        return fail(QStringLiteral("Not a regular file."));
    if (info.fileName().compare(QStringLiteral("GameSettings.ini"), Qt::CaseInsensitive) != 0)
        return fail(QStringLiteral("Only GameSettings.ini files may be modified."));
    if (info.size() > fileutil::kMaxConfigSize)
        return fail(QStringLiteral("File is too large to be a Siege configuration file."));
    // 1. Never inside an actual game installation, whether or not it was detected or registered.
    if (const QString install = GameDetector::installationContaining(path); !install.isEmpty())
        return fail(QStringLiteral("This file is inside the Rainbow Six Siege installation folder (%1). Files in the game installation are never "
                                   "modified; your own settings are in Documents\\My Games\\Rainbow Six - Siege.")
                        .arg(QDir::toNativeSeparators(install)));
    // 2. Folders registered as game installations (detected installs and the manually chosen game folder).
    for (const QString &dir : protectedDirs) {
        if (dir.isEmpty() || !fileutil::isWithin(path, dir))
            continue;
        if (GameDetector::isGameInstallation(dir))
            return fail(QStringLiteral("This file is inside the Rainbow Six Siege installation folder (%1). Files in the game installation are never "
                                       "modified.")
                            .arg(QDir::toNativeSeparators(dir)));
        // The registered folder is not an installation (no game executable or data). The only files
        // allowed in it are validated Siege settings files: the user's own configuration, which is
        // exactly what R6 STUDIO edits (typically the game folder was set to the settings folder).
        if (isValidatedSettingsFile(path))
            continue;
        return fail(QStringLiteral("This file is inside %1, which is set as the Rainbow Six Siege game folder, and it is not a Siege settings file "
                                   "(Documents\\My Games\\Rainbow Six - Siege\\<profile>\\GameSettings.ini). It was not modified.")
                        .arg(QDir::toNativeSeparators(dir)));
    }
    return true;
}

} // namespace r6
