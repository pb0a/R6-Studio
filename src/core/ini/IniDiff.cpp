#include "core/ini/IniDiff.h"

#include <QHash>
#include <QSet>
#include <algorithm>

namespace r6 {

namespace {
QString idOf(const QString &section, const QString &key) { return section.toLower() + QLatin1Char('/') + key.toLower(); }
} // namespace

QList<DiffEntry> IniDiff::compare(const IniDocument &a, const IniDocument &b, bool includeSame)
{
    QList<DiffEntry> out;
    QHash<QString, IniDocument::Entry> bMap;
    QList<QString> bOrder;
    for (const auto &e : b.entries()) {
        const QString id = idOf(e.section, e.key);
        if (!bMap.contains(id)) {
            bMap.insert(id, e);
            bOrder.append(id);
        }
    }
    QSet<QString> seenA;
    for (const auto &e : a.entries()) {
        const QString id = idOf(e.section, e.key);
        if (seenA.contains(id))
            continue;
        seenA.insert(id);
        DiffEntry d;
        d.section = e.section;
        d.key = e.key;
        d.a = e.value;
        d.category = categorize(e.section, e.key);
        if (bMap.contains(id)) {
            d.b = bMap.value(id).value;
            d.kind = (*d.a == *d.b) ? DiffEntry::Kind::Same : DiffEntry::Kind::Changed;
        } else {
            d.kind = DiffEntry::Kind::OnlyA;
        }
        if (d.kind != DiffEntry::Kind::Same || includeSame)
            out.append(d);
    }
    for (const QString &id : bOrder) {
        if (seenA.contains(id))
            continue;
        const auto &e = bMap.value(id);
        DiffEntry d;
        d.section = e.section;
        d.key = e.key;
        d.b = e.value;
        d.kind = DiffEntry::Kind::OnlyB;
        d.category = categorize(e.section, e.key);
        out.append(d);
    }
    return out;
}

QJsonObject iniValuesToJson(const QList<IniValue> &values)
{
    QJsonObject o;
    for (const IniValue &v : values)
        o.insert(v.section + QLatin1Char('/') + v.key, v.value);
    return o;
}

QList<IniValue> iniValuesFromJson(const QJsonObject &o)
{
    QList<IniValue> out;
    for (auto it = o.begin(); it != o.end() && out.size() < 1000; ++it) {
        const qsizetype slash = it.key().indexOf(QLatin1Char('/'));
        const IniValue v{it.key().left(slash), it.key().mid(slash + 1), it.value().toString()};
        const QString line = v.section + v.key + v.value;
        const bool oneLine = std::none_of(line.begin(), line.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
        if (slash > 0 && !v.key.isEmpty() && !v.key.contains(QLatin1Char('=')) && !v.key.startsWith(QLatin1Char('[')) && !v.section.contains(QLatin1Char(']'))
            && it.value().isString() && oneLine && line.size() < 2000)
            out.append(v);
    }
    return out;
}

QList<IniValue> IniDiff::valuesOf(const IniDocument &source)
{
    QList<IniValue> out;
    QSet<QString> seen;
    for (const auto &e : source.entries()) {
        const QString id = idOf(e.section, e.key);
        if (seen.contains(id))
            continue;
        seen.insert(id);
        out.append({e.section, e.key, e.value});
    }
    return out;
}

QList<ChangeEntry> IniDiff::changes(const IniDocument &target, const QList<IniValue> &values)
{
    QList<ChangeEntry> out;
    for (const IniValue &v : values) {
        ChangeEntry c;
        c.section = target.canonicalSection(v.section);
        c.key = v.key;
        c.newValue = v.value;
        c.category = categorize(v.section, v.key);
        c.oldValue = target.value(v.section, v.key);
        if (!c.oldValue)
            c.kind = ChangeEntry::Kind::Added;
        else if (*c.oldValue == v.value)
            c.kind = ChangeEntry::Kind::Unchanged;
        else
            c.kind = ChangeEntry::Kind::Modified;
        out.append(c);
    }
    return out;
}

QString IniDiff::kindName(DiffEntry::Kind k)
{
    switch (k) {
    case DiffEntry::Kind::Same: return QStringLiteral("Same");
    case DiffEntry::Kind::Changed: return QStringLiteral("Different");
    case DiffEntry::Kind::OnlyA: return QStringLiteral("Only in A");
    case DiffEntry::Kind::OnlyB: return QStringLiteral("Only in B");
    }
    return {};
}

QString IniDiff::kindName(ChangeEntry::Kind k)
{
    switch (k) {
    case ChangeEntry::Kind::Modified: return QStringLiteral("Modified");
    case ChangeEntry::Kind::Added: return QStringLiteral("Added");
    case ChangeEntry::Kind::Unchanged: return QStringLiteral("Unchanged");
    }
    return {};
}

} // namespace r6
