#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace r6 {

/// Lossless INI document.
///
/// Every line of the original file (comments, blank lines, unknown keys,
/// malformed lines, ordering, spacing, line endings, BOM and encoding) is kept,
/// so `serialize()` of an unmodified document reproduces the input byte-for-byte.
/// Edits only touch the specific lines involved.
class IniDocument
{
public:
    enum class LineType { Blank, Comment, Section, KeyValue, Invalid };
    enum class Encoding { Utf8, Utf16LE, Utf16BE, Latin1 };

    struct Line
    {
        LineType type = LineType::Blank;
        QString raw;      ///< exact text of the line (without line terminator)
        QString section;  ///< owning section ("" before the first header)
        QString key;      ///< KeyValue only (trimmed)
        QString value;    ///< KeyValue only (trimmed)
    };

    struct Entry
    {
        QString section;
        QString key;
        QString value;
        int line = -1; ///< 0-based line index
    };

    IniDocument() = default;

    static IniDocument fromBytes(const QByteArray &bytes);
    static IniDocument fromText(const QString &text);
    /// Loads a file; returns std::nullopt and fills `error` on failure.
    static std::optional<IniDocument> load(const QString &path, QString *error);

    QByteArray serialize() const;
    QString toText() const;

    bool isEmpty() const { return m_lines.isEmpty(); }
    const QList<Line> &lines() const { return m_lines; }
    QStringList sections() const;
    QList<Entry> entries() const;
    int keyCount() const;
    int invalidLineCount() const;
    /// Keys that appear more than once in the same section, formatted as "Section/Key".
    QStringList duplicateKeys() const;

    bool hasSection(const QString &section) const;
    /// Case-insensitive lookup of the first occurrence of section/key.
    std::optional<QString> value(const QString &section, const QString &key) const;
    /// Finds a key in any section; returns the section via `foundSection`.
    std::optional<QString> findValue(const QString &key, QString *foundSection = nullptr) const;
    /// Returns the original spelling of a section name (case-insensitive match).
    QString canonicalSection(const QString &section) const;

    /// Sets a value. Existing lines are rewritten in place (keeping key spelling and
    /// spacing); missing keys are appended to their section; missing sections are
    /// appended to the end. Returns true if the document changed.
    bool setValue(const QString &section, const QString &key, const QString &value);
    bool removeKey(const QString &section, const QString &key);

    /// Description of a key taken from the file's own comments (Siege writes lines such as
    /// ";DefaultFOV       => Default vertical field of view (degrees)"). Empty if none.
    QString commentDocFor(const QString &key) const;

    Encoding encoding() const { return m_encoding; }
    bool hasBom() const { return m_bom; }
    QString lineEnding() const { return m_eol; }

private:
    void parse(const QString &text);
    int findKeyLine(const QString &section, const QString &key) const;
    int findSectionHeader(const QString &section) const;
    static Line parseLine(const QString &raw, const QString &currentSection);

    QList<Line> m_lines;
    Encoding m_encoding = Encoding::Utf8;
    bool m_bom = false;
    QString m_eol = QStringLiteral("\r\n");
    bool m_trailingNewline = true;
};

} // namespace r6
