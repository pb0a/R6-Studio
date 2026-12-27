#pragma once

#include "core/presets/PresetStore.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace r6 {

class IniDocument;

struct PresetImportResult
{
    QList<Preset> presets;
    QString format;          ///< "INI", "JSON", "R6 STUDIO preset", "Text"
    QStringList recognized;  ///< human-readable list of identified values
    QStringList ignored;     ///< lines / keys that were not understood
    QString error;
    bool ok() const { return error.isEmpty() && !presets.isEmpty(); }
};

/// Turns INI files, JSON files and plain-text notes into presets, identifying the
/// sensitivity values they contain. Nothing is saved: the UI shows the result for review first.
class PresetImporter
{
public:
    static PresetImportResult importFile(const QString &path);
    /// A settings file: the sensitivity, and every other setting except what describes one PC.
    static PresetImportResult fromIni(const IniDocument &doc, const QString &name);
    static PresetImportResult fromJson(const QByteArray &bytes, const QString &name);
    static PresetImportResult fromText(const QString &text, const QString &name);
};

} // namespace r6
