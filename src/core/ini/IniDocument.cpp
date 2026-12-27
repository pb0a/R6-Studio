#include "core/ini/IniDocument.h"

#include "core/utilities/FileUtil.h"

#include <QHash>
#include <QSet>
#include <QStringDecoder>
#include <QStringEncoder>

namespace r6 {

namespace {

bool equalsCi(const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

} // namespace

IniDocument::Line IniDocument::parseLine(const QString &raw, const QString &currentSection)
{
    Line line;
    line.raw = raw;
    line.section = currentSection;
    const QString t = raw.trimmed();
    if (t.isEmpty()) {
        line.type = LineType::Blank;
    } else if (t.startsWith(QLatin1Char(';')) || t.startsWith(QLatin1Char('#'))) {
        line.type = LineType::Comment;
    } else if (t.startsWith(QLatin1Char('['))) {
        const int close = t.indexOf(QLatin1Char(']'));
        if (close > 1) {
            line.type = LineType::Section;
            line.section = t.mid(1, close - 1).trimmed();
        } else {
            line.type = LineType::Invalid;
        }
    } else {
        const int eq = raw.indexOf(QLatin1Char('='));
        if (eq > 0 && !raw.left(eq).trimmed().isEmpty()) {
            line.type = LineType::KeyValue;
            line.key = raw.left(eq).trimmed();
            line.value = raw.mid(eq + 1).trimmed();
        } else {
            line.type = LineType::Invalid;
        }
    }
    return line;
}

void IniDocument::parse(const QString &text)
{
    m_lines.clear();
    // Detect dominant line ending.
    m_eol = text.contains(QStringLiteral("\r\n")) ? QStringLiteral("\r\n")
                                                  : (text.contains(QLatin1Char('\n')) ? QStringLiteral("\n") : QStringLiteral("\r\n"));
    m_trailingNewline = text.endsWith(QLatin1Char('\n'));

    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList rawLines = normalized.split(QLatin1Char('\n'));
    if (m_trailingNewline && !rawLines.isEmpty() && rawLines.last().isEmpty())
        rawLines.removeLast();

    QString section;
    for (const QString &raw : rawLines) {
        Line l = parseLine(raw, section);
        if (l.type == LineType::Section)
            section = l.section;
        m_lines.append(l);
    }
}

IniDocument IniDocument::fromText(const QString &text)
{
    IniDocument doc;
    doc.parse(text);
    return doc;
}

IniDocument IniDocument::fromBytes(const QByteArray &bytes)
{
    IniDocument doc;
    QString text;
    if (bytes.startsWith("\xEF\xBB\xBF")) {
        doc.m_bom = true;
        doc.m_encoding = Encoding::Utf8;
        text = QString::fromUtf8(bytes.mid(3));
    } else if (bytes.startsWith("\xFF\xFE")) {
        doc.m_bom = true;
        doc.m_encoding = Encoding::Utf16LE;
        QStringDecoder dec(QStringDecoder::Utf16LE);
        text = dec(bytes.mid(2));
    } else if (bytes.startsWith("\xFE\xFF")) {
        doc.m_bom = true;
        doc.m_encoding = Encoding::Utf16BE;
        QStringDecoder dec(QStringDecoder::Utf16BE);
        text = dec(bytes.mid(2));
    } else {
        QStringDecoder dec(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        text = dec(bytes);
        if (dec.hasError()) {
            doc.m_encoding = Encoding::Latin1;
            text = QString::fromLatin1(bytes);
        } else {
            doc.m_encoding = Encoding::Utf8;
        }
    }
    doc.parse(text);
    return doc;
}

std::optional<IniDocument> IniDocument::load(const QString &path, QString *error)
{
    QByteArray bytes;
    if (!fileutil::readAll(path, &bytes, error))
        return std::nullopt;
    if (bytes.contains('\0') && !bytes.startsWith("\xFF\xFE") && !bytes.startsWith("\xFE\xFF")) {
        if (error)
            *error = QStringLiteral("The file contains binary data and is not a text INI file.");
        return std::nullopt;
    }
    return fromBytes(bytes);
}

QString IniDocument::toText() const
{
    QString out;
    for (int i = 0; i < m_lines.size(); ++i) {
        out += m_lines[i].raw;
        if (i + 1 < m_lines.size() || m_trailingNewline)
            out += m_eol;
    }
    return out;
}

QByteArray IniDocument::serialize() const
{
    const QString text = toText();
    switch (m_encoding) {
    case Encoding::Utf16LE: {
        QStringEncoder enc(QStringEncoder::Utf16LE);
        QByteArray b = enc(text);
        return m_bom ? QByteArray("\xFF\xFE", 2) + b : b;
    }
    case Encoding::Utf16BE: {
        QStringEncoder enc(QStringEncoder::Utf16BE);
        QByteArray b = enc(text);
        return m_bom ? QByteArray("\xFE\xFF", 2) + b : b;
    }
    case Encoding::Latin1:
        return text.toLatin1();
    case Encoding::Utf8:
    default:
        return m_bom ? QByteArray("\xEF\xBB\xBF") + text.toUtf8() : text.toUtf8();
    }
}

QStringList IniDocument::sections() const
{
    QStringList out;
    QSet<QString> seen;
    for (const Line &l : m_lines) {
        if (l.type == LineType::Section && !seen.contains(l.section.toLower())) {
            seen.insert(l.section.toLower());
            out << l.section;
        }
    }
    return out;
}

QList<IniDocument::Entry> IniDocument::entries() const
{
    QList<Entry> out;
    for (int i = 0; i < m_lines.size(); ++i) {
        const Line &l = m_lines[i];
        if (l.type == LineType::KeyValue)
            out.append({l.section, l.key, l.value, i});
    }
    return out;
}

int IniDocument::keyCount() const
{
    int n = 0;
    for (const Line &l : m_lines)
        n += l.type == LineType::KeyValue;
    return n;
}

int IniDocument::invalidLineCount() const
{
    int n = 0;
    for (const Line &l : m_lines)
        n += l.type == LineType::Invalid;
    return n;
}

QStringList IniDocument::duplicateKeys() const
{
    QHash<QString, int> counts;
    QHash<QString, QString> display;
    for (const Line &l : m_lines) {
        if (l.type != LineType::KeyValue)
            continue;
        const QString id = l.section.toLower() + QLatin1Char('/') + l.key.toLower();
        counts[id]++;
        display[id] = l.section + QLatin1Char('/') + l.key;
    }
    QStringList out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        if (it.value() > 1)
            out << display.value(it.key());
    out.sort();
    return out;
}

bool IniDocument::hasSection(const QString &section) const { return findSectionHeader(section) >= 0 || section.isEmpty(); }

QString IniDocument::canonicalSection(const QString &section) const
{
    for (const Line &l : m_lines)
        if (l.type == LineType::Section && equalsCi(l.section, section))
            return l.section;
    return section;
}

int IniDocument::findSectionHeader(const QString &section) const
{
    for (int i = 0; i < m_lines.size(); ++i)
        if (m_lines[i].type == LineType::Section && equalsCi(m_lines[i].section, section))
            return i;
    return -1;
}

int IniDocument::findKeyLine(const QString &section, const QString &key) const
{
    for (int i = 0; i < m_lines.size(); ++i) {
        const Line &l = m_lines[i];
        if (l.type == LineType::KeyValue && equalsCi(l.section, section) && equalsCi(l.key, key))
            return i;
    }
    return -1;
}

std::optional<QString> IniDocument::value(const QString &section, const QString &key) const
{
    const int i = findKeyLine(section, key);
    if (i < 0)
        return std::nullopt;
    return m_lines[i].value;
}

std::optional<QString> IniDocument::findValue(const QString &key, QString *foundSection) const
{
    for (const Line &l : m_lines) {
        if (l.type == LineType::KeyValue && equalsCi(l.key, key)) {
            if (foundSection)
                *foundSection = l.section;
            return l.value;
        }
    }
    return std::nullopt;
}

bool IniDocument::setValue(const QString &section, const QString &key, const QString &value)
{
    const int existing = findKeyLine(section, key);
    if (existing >= 0) {
        Line &l = m_lines[existing];
        if (l.value == value)
            return false;
        // Keep everything up to and including '=' plus any spacing that followed it.
        const int eq = l.raw.indexOf(QLatin1Char('='));
        int valueStart = eq + 1;
        while (valueStart < l.raw.size() && (l.raw[valueStart] == QLatin1Char(' ') || l.raw[valueStart] == QLatin1Char('\t')))
            ++valueStart;
        l.raw = l.raw.left(valueStart) + value;
        l.value = value;
        return true;
    }

    Line newLine;
    newLine.type = LineType::KeyValue;
    newLine.key = key;
    newLine.value = value;
    newLine.raw = key + QLatin1Char('=') + value;

    if (section.isEmpty()) {
        // Global key: insert before the first section header.
        int insertAt = 0;
        while (insertAt < m_lines.size() && m_lines[insertAt].type != LineType::Section)
            ++insertAt;
        newLine.section = QString();
        m_lines.insert(insertAt, newLine);
        return true;
    }

    const int header = findSectionHeader(section);
    if (header >= 0) {
        newLine.section = m_lines[header].section;
        // Insert after the last key/value line of this section.
        int insertAt = header + 1;
        for (int i = header + 1; i < m_lines.size(); ++i) {
            if (m_lines[i].type == LineType::Section)
                break;
            if (m_lines[i].type == LineType::KeyValue || m_lines[i].type == LineType::Comment)
                insertAt = i + 1;
        }
        m_lines.insert(insertAt, newLine);
        return true;
    }

    // New section at the end of the file.
    if (!m_lines.isEmpty() && m_lines.last().type != LineType::Blank) {
        Line blank;
        blank.section = m_lines.last().section;
        m_lines.append(blank);
    }
    Line headerLine;
    headerLine.type = LineType::Section;
    headerLine.section = section;
    headerLine.raw = QLatin1Char('[') + section + QLatin1Char(']');
    m_lines.append(headerLine);
    newLine.section = section;
    m_lines.append(newLine);
    m_trailingNewline = true;
    return true;
}

QString IniDocument::commentDocFor(const QString &key) const
{
    const QString wanted = key.trimmed().toLower();
    for (int i = 0; i < m_lines.size(); ++i) {
        if (m_lines[i].type != LineType::Comment)
            continue;
        const QString text = m_lines[i].raw.trimmed().mid(1).trimmed();
        const int arrow = text.indexOf(QStringLiteral("=>"));
        QString name;
        QString desc;
        if (arrow > 0) {
            name = text.left(arrow).trimmed();
            desc = text.mid(arrow + 2).trimmed();
        } else {
            // "NVReflex. 0 : Disable, 1 : ReflexOn" style
            const int dot = text.indexOf(QLatin1Char('.'));
            if (dot <= 0 || text.left(dot).contains(QLatin1Char(' ')))
                continue;
            name = text.left(dot).trimmed();
            desc = text.mid(dot + 1).trimmed();
        }
        if (name.isEmpty() || name.contains(QLatin1Char(' ')))
            continue;
        // Name patterns used by the game: "ResolutionXXX" (prefix) and "InitialWindowPositionX/Y" (variants).
        bool match = false;
        const QString lname = name.toLower();
        if (lname.endsWith(QStringLiteral("xxx")))
            match = wanted.startsWith(lname.chopped(3));
        else if (lname.contains(QLatin1Char('/'))) {
            const int slash = lname.indexOf(QLatin1Char('/'));
            const QString base = lname.left(slash - 1);
            for (const QString &suffix : lname.mid(slash - 1).split(QLatin1Char('/')))
                match |= wanted == base + suffix;
        } else {
            match = wanted == lname;
        }
        if (!match)
            continue;
        // Continuation lines (indented comments) belong to the same description.
        QStringList parts;
        if (!desc.isEmpty())
            parts << desc;
        for (int j = i + 1; j < m_lines.size() && j < i + 40; ++j) {
            if (m_lines[j].type != LineType::Comment)
                break;
            const QString raw = m_lines[j].raw.trimmed().mid(1);
            if (raw.contains(QStringLiteral("=>")) || (!raw.isEmpty() && !raw.at(0).isSpace()))
                break;
            if (!raw.trimmed().isEmpty())
                parts << raw.trimmed();
        }
        return parts.join(QLatin1Char('\n'));
    }
    return {};
}

bool IniDocument::removeKey(const QString &section, const QString &key)
{
    const int i = findKeyLine(section, key);
    if (i < 0)
        return false;
    m_lines.removeAt(i);
    return true;
}

} // namespace r6
