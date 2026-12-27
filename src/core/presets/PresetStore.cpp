#include "core/presets/PresetStore.h"

#include "core/utilities/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace r6 {

QList<IniValue> Preset::iniValues() const
{
    QList<IniValue> out = settings.toIniValues(true);
    QSet<QString> ids;
    for (const IniValue &v : std::as_const(out))
        ids.insert((v.section + QLatin1Char('/') + v.key).toLower());
    for (const IniValue &v : game)
        if (!ids.contains((v.section + QLatin1Char('/') + v.key).toLower()))
            out.append(v);
    return out;
}

QJsonObject Preset::toJson() const
{
    QJsonArray tagArr;
    for (const QString &t : tags)
        tagArr.append(t);
    QJsonObject o{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("description"), description},
        {QStringLiteral("category"), category},
        {QStringLiteral("tags"), tagArr},
        {QStringLiteral("favorite"), favorite},
        {QStringLiteral("created"), created.toString(Qt::ISODate)},
        {QStringLiteral("modified"), modified.toString(Qt::ISODate)},
        {QStringLiteral("lastUsed"), lastUsed.isValid() ? QJsonValue(lastUsed.toString(Qt::ISODate)) : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("origin"), origin},
        {QStringLiteral("settings"), settings.toJson()},
    };
    if (!game.isEmpty())
        o.insert(QStringLiteral("game"), iniValuesToJson(game));
    return o;
}

Preset Preset::fromJson(const QJsonObject &o)
{
    Preset p;
    p.id = o.value(QStringLiteral("id")).toString();
    p.name = o.value(QStringLiteral("name")).toString();
    p.description = o.value(QStringLiteral("description")).toString();
    p.category = o.value(QStringLiteral("category")).toString();
    for (const QJsonValue &t : o.value(QStringLiteral("tags")).toArray())
        if (!t.toString().trimmed().isEmpty())
            p.tags << t.toString().trimmed();
    p.favorite = o.value(QStringLiteral("favorite")).toBool();
    p.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODate);
    p.modified = QDateTime::fromString(o.value(QStringLiteral("modified")).toString(), Qt::ISODate);
    p.lastUsed = QDateTime::fromString(o.value(QStringLiteral("lastUsed")).toString(), Qt::ISODate);
    p.origin = o.value(QStringLiteral("origin")).toString();
    p.settings = SensitivityProfile::fromJson(o.value(QStringLiteral("settings")).toObject());
    p.game = iniValuesFromJson(o.value(QStringLiteral("game")).toObject());
    if (!p.created.isValid())
        p.created = QDateTime::currentDateTime();
    if (!p.modified.isValid())
        p.modified = p.created;
    return p;
}

PresetStore::PresetStore(QString file) : m_file(std::move(file)) {}

bool PresetStore::load(QString *error)
{
    m_presets.clear();
    QFile f(m_file);
    if (!f.exists())
        return true;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        // Keep the unreadable file aside instead of silently overwriting the user's presets.
        f.close();
        const QString aside = m_file + QStringLiteral(".corrupt-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QFile::copy(m_file, aside);
        if (error) *error = QStringLiteral("presets.json could not be read (%1). A copy was kept at %2.").arg(pe.errorString(), QDir::toNativeSeparators(aside));
        return false;
    }
    for (const QJsonValue &v : doc.object().value(QStringLiteral("presets")).toArray()) {
        Preset p = Preset::fromJson(v.toObject());
        if (p.id.isEmpty())
            p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_presets.append(p);
    }
    return true;
}

bool PresetStore::save(QString *error) const
{
    QJsonArray arr;
    for (const Preset &p : m_presets)
        arr.append(p.toJson());
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-presets")}, {QStringLiteral("version"), 1}, {QStringLiteral("presets"), arr}};
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QString err;
    const bool ok = fileutil::writeAtomic(m_file, QJsonDocument(root).toJson(QJsonDocument::Indented), &err);
    m_lastError = err;
    if (error)
        *error = err;
    return ok;
}

const Preset *PresetStore::find(const QString &id) const
{
    for (const Preset &p : m_presets)
        if (p.id == id)
            return &p;
    return nullptr;
}

Preset PresetStore::add(Preset p)
{
    p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QDateTime now = QDateTime::currentDateTime();
    if (!p.created.isValid())
        p.created = now;
    p.modified = now;
    p.name = p.name.trimmed().isEmpty() ? uniqueName(QStringLiteral("New preset")) : p.name.trimmed();
    m_presets.append(p);
    save();
    return p;
}

bool PresetStore::update(const Preset &p)
{
    for (Preset &existing : m_presets) {
        if (existing.id == p.id) {
            existing = p;
            existing.modified = QDateTime::currentDateTime();
            return save();
        }
    }
    return false;
}

bool PresetStore::putSynced(Preset p)
{
    if (p.id.isEmpty())
        return false;
    p.modified = QDateTime::currentDateTime();
    for (Preset &existing : m_presets) {
        if (existing.id == p.id) {
            p.created = existing.created;
            p.lastUsed = existing.lastUsed;
            if (p.origin.isEmpty())
                p.origin = existing.origin;
            existing = p;
            return save();
        }
    }
    if (!p.created.isValid())
        p.created = p.modified;
    m_presets.append(p);
    return save();
}

bool PresetStore::remove(const QString &id)
{
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets[i].id == id) {
            m_presets.removeAt(i);
            return save();
        }
    }
    return false;
}

std::optional<Preset> PresetStore::duplicate(const QString &id)
{
    const Preset *src = find(id);
    if (!src)
        return std::nullopt;
    Preset copy = *src;
    copy.name = uniqueName(src->name + QStringLiteral(" (copy)"));
    copy.created = QDateTime();
    copy.lastUsed = QDateTime();
    copy.favorite = false;
    return add(copy);
}

void PresetStore::markUsed(const QString &id)
{
    for (Preset &p : m_presets)
        if (p.id == id) {
            p.lastUsed = QDateTime::currentDateTime();
            save();
            return;
        }
}

void PresetStore::setFavorite(const QString &id, bool favorite)
{
    for (Preset &p : m_presets)
        if (p.id == id) {
            p.favorite = favorite;
            save();
            return;
        }
}

QStringList PresetStore::categories() const
{
    QSet<QString> s;
    for (const Preset &p : m_presets)
        if (!p.category.trimmed().isEmpty())
            s.insert(p.category.trimmed());
    QStringList l(s.begin(), s.end());
    l.sort(Qt::CaseInsensitive);
    return l;
}

QStringList PresetStore::allTags() const
{
    QSet<QString> s;
    for (const Preset &p : m_presets)
        for (const QString &t : p.tags)
            s.insert(t);
    QStringList l(s.begin(), s.end());
    l.sort(Qt::CaseInsensitive);
    return l;
}

QList<Preset> PresetStore::recent(int count) const
{
    QList<Preset> used;
    for (const Preset &p : m_presets)
        if (p.lastUsed.isValid())
            used.append(p);
    std::sort(used.begin(), used.end(), [](const Preset &a, const Preset &b) { return a.lastUsed > b.lastUsed; });
    return used.mid(0, count);
}

QString PresetStore::uniqueName(const QString &base) const
{
    auto taken = [&](const QString &n) {
        for (const Preset &p : m_presets)
            if (p.name.compare(n, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    };
    if (!taken(base))
        return base;
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1 %2").arg(base).arg(i);
        if (!taken(n))
            return n;
    }
}

bool PresetStore::exportPresets(const QList<Preset> &presets, const QString &path, QString *error)
{
    QJsonArray arr;
    for (const Preset &p : presets)
        arr.append(p.toJson());
    QJsonObject root{{QStringLiteral("format"), QStringLiteral("r6studio-presets")}, {QStringLiteral("version"), 1}, {QStringLiteral("presets"), arr}};
    return fileutil::writeAtomic(path, QJsonDocument(root).toJson(QJsonDocument::Indented), error);
}

} // namespace r6
