#include "core/presets/PresetImporter.h"

#include "core/ini/IniDocument.h"
#include "core/pro_settings/ProDatabase.h"
#include "core/utilities/FileUtil.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

enum class Field { None, Dpi, H, V, Both, Mult, Fov, Aspect, AdsGlobal, AdsScope, AdsMult, XFactor, LegacyAds, Name };

QString normKey(QString k)
{
    k = k.toLower();
    static const QRegularExpression strip(QStringLiteral("[\\s_\\-()\\[\\]:]"));
    k.remove(strip);
    return k;
}

Field fieldFor(const QString &rawKey, int *scope, bool *older)
{
    const QString k = normKey(rawKey);
    static const QHash<QString, Field> map = {
        {QStringLiteral("dpi"), Field::Dpi}, {QStringLiteral("cpi"), Field::Dpi}, {QStringLiteral("mousedpi"), Field::Dpi},
        {QStringLiteral("horizontal"), Field::H}, {QStringLiteral("horizontalsensitivity"), Field::H}, {QStringLiteral("hsens"), Field::H},
        {QStringLiteral("h"), Field::H}, {QStringLiteral("x"), Field::H}, {QStringLiteral("yaw"), Field::H},
        {QStringLiteral("mouseyawsensitivity"), Field::H}, {QStringLiteral("horz"), Field::H}, {QStringLiteral("horzsens"), Field::H},
        {QStringLiteral("horizontalsens"), Field::H}, {QStringLiteral("xsens"), Field::H},
        {QStringLiteral("vertical"), Field::V}, {QStringLiteral("verticalsensitivity"), Field::V}, {QStringLiteral("vsens"), Field::V},
        {QStringLiteral("v"), Field::V}, {QStringLiteral("y"), Field::V}, {QStringLiteral("pitch"), Field::V},
        {QStringLiteral("mousepitchsensitivity"), Field::V}, {QStringLiteral("vert"), Field::V}, {QStringLiteral("vertsens"), Field::V},
        {QStringLiteral("verticalsens"), Field::V}, {QStringLiteral("ysens"), Field::V},
        {QStringLiteral("sens"), Field::Both}, {QStringLiteral("sensitivity"), Field::Both}, {QStringLiteral("mousesensitivity"), Field::Both},
        {QStringLiteral("ingamesensitivity"), Field::Both}, {QStringLiteral("ingamesens"), Field::Both},
        {QStringLiteral("multiplier"), Field::Mult}, {QStringLiteral("mousemultiplier"), Field::Mult}, {QStringLiteral("mult"), Field::Mult},
        {QStringLiteral("sensitivitymultiplier"), Field::Mult}, {QStringLiteral("mousesensitivitymultiplierunit"), Field::Mult},
        {QStringLiteral("mousesensitivitymultiplier"), Field::Mult},
        {QStringLiteral("fov"), Field::Fov}, {QStringLiteral("fieldofview"), Field::Fov},
        {QStringLiteral("aspect"), Field::Aspect}, {QStringLiteral("aspectratio"), Field::Aspect},
        {QStringLiteral("ads"), Field::AdsGlobal}, {QStringLiteral("adsglobal"), Field::AdsGlobal},
        {QStringLiteral("adsmousesensitivityglobal"), Field::AdsGlobal}, {QStringLiteral("adssensitivity"), Field::AdsGlobal},
        {QStringLiteral("adssens"), Field::AdsGlobal},
        {QStringLiteral("adsmultiplier"), Field::AdsMult}, {QStringLiteral("adsmousemultiplierunit"), Field::AdsMult},
        {QStringLiteral("adsmultiplierunit"), Field::AdsMult},
        {QStringLiteral("xfactoraiming"), Field::XFactor}, {QStringLiteral("xfactor"), Field::XFactor},
        {QStringLiteral("aimdownsightsmouse"), Field::LegacyAds},
        {QStringLiteral("name"), Field::Name}, {QStringLiteral("preset"), Field::Name}, {QStringLiteral("title"), Field::Name},
        {QStringLiteral("player"), Field::Name},
    };
    if (map.contains(k))
        return map.value(k);
    // ADS per zoom: "ADSMouseSensitivity2xHalf", "ads 2.5x", "2.5x", "1x"
    int idx = scopeIndexForId(rawKey.trimmed(), older);
    if (idx < 0) {
        QString s = k;
        if (s.startsWith(QStringLiteral("ads")))
            s = s.mid(3);
        idx = scopeIndexForId(s, older);
    }
    if (idx >= 0) {
        if (scope)
            *scope = idx;
        return Field::AdsScope;
    }
    return Field::None;
}

QList<double> numbersIn(const QString &value)
{
    static const QRegularExpression re(QStringLiteral("-?\\d+(?:[.,]\\d+)?"));
    QList<double> out;
    auto it = re.globalMatch(value);
    while (it.hasNext()) {
        QString n = it.next().captured(0);
        n.replace(QLatin1Char(','), QLatin1Char('.'));
        out << n.toDouble();
    }
    return out;
}

/// Applies one key/value to a profile; returns a description of what was recognised (empty = ignored).
QString applyField(SensitivityProfile &p, QString &name, const QString &key, const QString &value)
{
    int scope = -1;
    bool older = false;
    const Field f = fieldFor(key, &scope, &older);
    if (f == Field::None)
        return {};
    if (f == Field::Name) {
        name = value.trimmed();
        return QStringLiteral("Name: %1").arg(name);
    }
    if (f == Field::Aspect) {
        static const QRegularExpression ar(QStringLiteral("(\\d+(?:\\.\\d+)?)\\s*[:/x]\\s*(\\d+(?:\\.\\d+)?)"));
        const auto m = ar.match(value);
        if (m.hasMatch()) {
            p.aspectRatio = m.captured(1) + QLatin1Char(':') + m.captured(2);
            return QStringLiteral("Aspect ratio: %1").arg(p.aspectRatio);
        }
        return {};
    }
    const QList<double> nums = numbersIn(value);
    if (nums.isEmpty())
        return {};
    const double v = nums.first();
    switch (f) {
    case Field::Dpi:
        if (v < 50 || v > 64000) return {};
        p.dpi = int(std::lround(v));
        return QStringLiteral("DPI: %1").arg(*p.dpi);
    case Field::H:
        p.horizontal = v;
        return QStringLiteral("Horizontal: %1").arg(v);
    case Field::V:
        p.vertical = v;
        return QStringLiteral("Vertical: %1").arg(v);
    case Field::Both:
        p.horizontal = v;
        p.vertical = nums.size() >= 2 ? nums[1] : v;
        return QStringLiteral("Sensitivity: %1 / %2").arg(*p.horizontal).arg(*p.vertical);
    case Field::Mult:
        if (v <= 0) return {};
        p.multiplier = v;
        return QStringLiteral("Multiplier: %1").arg(SensitivityProfile::formatMultiplier(v));
    case Field::Fov:
        p.fov = v;
        return QStringLiteral("FOV: %1").arg(v);
    case Field::AdsGlobal:
        p.adsGlobal = v;
        return QStringLiteral("ADS: %1").arg(v);
    case Field::AdsScope:
        if (older && p.adsScopes[scope])
            return {};
        p.adsScopes[scope] = v;
        return QStringLiteral("ADS %1: %2").arg(QString::fromLatin1(scopes()[scope].label)).arg(v);
    case Field::AdsMult:
        p.adsMultiplier = v;
        return QStringLiteral("ADS multiplier: %1").arg(SensitivityProfile::formatMultiplier(v));
    case Field::XFactor:
        p.xFactorAiming = v;
        return QStringLiteral("XFactorAiming: %1").arg(SensitivityProfile::formatMultiplier(v));
    case Field::LegacyAds:
        p.legacyAds = v;
        return QStringLiteral("ADS (legacy): %1").arg(v);
    default:
        return {};
    }
}

bool hasAnyValue(const SensitivityProfile &p)
{
    return p.dpi || p.horizontal || p.vertical || p.multiplier || p.hasAnyAds() || p.fov;
}

Preset makePreset(const SensitivityProfile &p, const QString &name, const QString &origin)
{
    Preset preset;
    preset.name = name;
    preset.settings = p;
    preset.origin = origin;
    preset.category = QStringLiteral("Imported");
    return preset;
}

void genericJson(const QJsonObject &o, SensitivityProfile &p, QString &name, PresetImportResult &r, int depth = 0)
{
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (it.value().isObject() && depth < 2) {
            if (it.key().compare(QStringLiteral("ads"), Qt::CaseInsensitive) == 0) {
                const QJsonObject ads = it.value().toObject();
                for (auto a = ads.begin(); a != ads.end(); ++a) {
                    bool older = false;
                    const int idx = scopeIndexForId(a.key(), &older);
                    if (idx >= 0 && !(older && p.adsScopes[idx]) && a.value().isDouble()) {
                        p.adsScopes[idx] = a.value().toDouble();
                        r.recognized << QStringLiteral("ADS %1: %2").arg(QString::fromLatin1(scopes()[idx].label)).arg(a.value().toDouble());
                    }
                }
                continue;
            }
            genericJson(it.value().toObject(), p, name, r, depth + 1);
            continue;
        }
        QString value;
        if (it.value().isDouble())
            value = QString::number(it.value().toDouble(), 'g', 10);
        else if (it.value().isString())
            value = it.value().toString();
        else
            continue;
        const QString rec = applyField(p, name, it.key(), value);
        if (rec.isEmpty())
            r.ignored << it.key();
        else
            r.recognized << rec;
    }
}

} // namespace

PresetImportResult PresetImporter::fromIni(const IniDocument &doc, const QString &name)
{
    PresetImportResult r;
    r.format = QStringLiteral("INI");
    QString fovSource;
    SensitivityProfile p = SensitivityProfile::fromIni(doc, &fovSource);
    // Files from before Y11S3, and ones saved by older versions of R6 Studio, use other names for two scopes.
    for (const char *key : {"ADSMouseSensitivity3xHalf", "ADSMouseSensitivity12x"}) {
        const int scope = scopeIndexForId(QString::fromLatin1(key));
        bool ok = false;
        const double v = doc.findValue(QString::fromLatin1(key)).value_or(QString()).toDouble(&ok);
        if (ok && !p.adsScopes[scope])
            p.adsScopes[scope] = v;
    }
    if (p.horizontal) r.recognized << QStringLiteral("MouseYawSensitivity: %1").arg(*p.horizontal);
    if (p.vertical) r.recognized << QStringLiteral("MousePitchSensitivity: %1").arg(*p.vertical);
    if (p.multiplier) r.recognized << QStringLiteral("MouseSensitivityMultiplierUnit: %1").arg(SensitivityProfile::formatMultiplier(*p.multiplier));
    if (p.xFactorAiming) r.recognized << QStringLiteral("XFactorAiming: %1").arg(SensitivityProfile::formatMultiplier(*p.xFactorAiming));
    if (p.adsGlobal) r.recognized << QStringLiteral("ADS (global): %1").arg(*p.adsGlobal);
    for (int i = 0; i < kScopeCount; ++i)
        if (p.adsScopes[i])
            r.recognized << QStringLiteral("ADS %1: %2").arg(QString::fromLatin1(scopes()[i].label)).arg(*p.adsScopes[i]);
    if (p.adsMultiplier) r.recognized << QStringLiteral("ADS multiplier: %1").arg(SensitivityProfile::formatMultiplier(*p.adsMultiplier));
    if (p.fov) r.recognized << QStringLiteral("FOV: %1 (from %2)").arg(*p.fov).arg(fovSource);
    if (!p.aspectRatio.isEmpty()) r.recognized << QStringLiteral("Aspect ratio: %1").arg(p.aspectRatio);
    Preset preset = makePreset(p, name, QStringLiteral("import"));
    const QList<IniValue> own = p.toIniValues(true);
    for (const IniValue &v : IniDiff::valuesOf(doc)) {
        const bool held = std::any_of(own.begin(), own.end(), [&](const IniValue &o) { return o.key.compare(v.key, Qt::CaseInsensitive) == 0; });
        if (!held && !isOldScopeKey(v.key) && categorize(v.section, v.key) != Category::System)
            preset.game.append(v);
    }
    if (!p.horizontal && !p.vertical && !p.multiplier && !p.hasAnyAds()) {
        r.error = QStringLiteral("No sensitivity settings (MouseYawSensitivity, MousePitchSensitivity, MouseSensitivityMultiplierUnit, ADS) were found in this INI file.");
        return r;
    }
    if (!preset.game.isEmpty())
        r.recognized << QStringLiteral("%1 other settings").arg(preset.game.size());
    r.presets << preset;
    return r;
}

PresetImportResult PresetImporter::fromJson(const QByteArray &bytes, const QString &name)
{
    PresetImportResult r;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError) {
        r.error = QStringLiteral("Invalid JSON: %1").arg(pe.errorString());
        return r;
    }
    if (doc.isObject()) {
        const QJsonObject o = doc.object();
        const QString format = o.value(QStringLiteral("format")).toString();
        if (format == QLatin1String("r6studio-presets") || o.value(QStringLiteral("presets")).isArray()) {
            r.format = QStringLiteral("R6 STUDIO presets");
            for (const QJsonValue &v : o.value(QStringLiteral("presets")).toArray()) {
                Preset p = Preset::fromJson(v.toObject());
                p.id.clear();
                p.created = QDateTime();
                if (p.name.isEmpty())
                    p.name = name;
                r.presets << p;
                r.recognized << QStringLiteral("Preset: %1").arg(p.name);
            }
        } else if (format == QLatin1String("r6studio-pro-db") || o.value(QStringLiteral("players")).isArray()) {
            r.format = QStringLiteral("R6 STUDIO pro players");
            for (const QJsonValue &v : o.value(QStringLiteral("players")).toArray()) {
                const ProPlayer pro = ProPlayer::fromJson(v.toObject());
                Preset p = makePreset(pro.settings, pro.name, QStringLiteral("pro:") + pro.id);
                p.category = QStringLiteral("Pro");
                p.description = pro.team.isEmpty() ? QString() : pro.team;
                r.presets << p;
                r.recognized << QStringLiteral("Player: %1").arg(pro.name);
            }
        } else {
            r.format = QStringLiteral("JSON");
            SensitivityProfile p;
            QString n = name;
            genericJson(o, p, n, r);
            if (hasAnyValue(p))
                r.presets << makePreset(p, n, QStringLiteral("import"));
        }
    } else if (doc.isArray()) {
        r.format = QStringLiteral("JSON");
        int i = 1;
        for (const QJsonValue &v : doc.array()) {
            const QJsonObject o = v.toObject();
            if (o.contains(QStringLiteral("settings"))) {
                Preset p = Preset::fromJson(o);
                p.id.clear();
                p.created = QDateTime();
                r.presets << p;
                r.recognized << QStringLiteral("Preset: %1").arg(p.name);
            } else {
                SensitivityProfile p;
                QString n = QStringLiteral("%1 %2").arg(name).arg(i);
                genericJson(o, p, n, r);
                if (hasAnyValue(p))
                    r.presets << makePreset(p, n, QStringLiteral("import"));
            }
            ++i;
        }
    }
    if (r.presets.isEmpty() && r.error.isEmpty())
        r.error = QStringLiteral("No sensitivity values were found in this JSON file.");
    return r;
}

PresetImportResult PresetImporter::fromText(const QString &text, const QString &name)
{
    if (text.contains(QStringLiteral("[INPUT]"), Qt::CaseInsensitive)
        || text.contains(QStringLiteral("MouseYawSensitivity="), Qt::CaseInsensitive)) {
        PresetImportResult r = fromIni(IniDocument::fromText(text), name);
        r.format = QStringLiteral("Text (INI snippet)");
        return r;
    }
    PresetImportResult r;
    r.format = QStringLiteral("Text");
    SensitivityProfile p;
    QString n = name;
    static const QRegularExpression kv(QStringLiteral("^\\s*([A-Za-z][A-Za-z0-9 _.\\-()]*?)\\s*[:=]\\s*(.+?)\\s*$"));
    static const QRegularExpression spaced(QStringLiteral("^\\s*([A-Za-z][A-Za-z0-9 _.\\-]*?)\\s+(-?\\d[\\d.,/ ]*)\\s*$"));
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n;|]+")), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QStringLiteral("//")))
            continue;
        QRegularExpressionMatch m = kv.match(line);
        if (!m.hasMatch())
            m = spaced.match(line);
        if (!m.hasMatch()) {
            r.ignored << line;
            continue;
        }
        const QString rec = applyField(p, n, m.captured(1), m.captured(2));
        if (rec.isEmpty())
            r.ignored << line;
        else
            r.recognized << rec;
    }
    if (!hasAnyValue(p)) {
        r.error = QStringLiteral("No sensitivity values were recognised. Use lines such as \"DPI: 800\", \"Horizontal: 10\", \"Vertical: 10\", \"Multiplier: 0.02\".");
        return r;
    }
    r.presets << makePreset(p, n, QStringLiteral("import"));
    return r;
}

PresetImportResult PresetImporter::importFile(const QString &path)
{
    PresetImportResult r;
    QByteArray bytes;
    QString err;
    if (!fileutil::readAll(path, &bytes, &err, 8 * 1024 * 1024)) {
        r.error = err;
        return r;
    }
    const QFileInfo fi(path);
    const QString base = fi.completeBaseName();
    const QString ext = fi.suffix().toLower();
    if (ext == QLatin1String("ini") || ext == QLatin1String("cfg")) {
        return fromIni(IniDocument::fromBytes(bytes), base);
    }
    if (ext == QLatin1String("json") || ext == QLatin1String("r6preset")) {
        return fromJson(bytes, base);
    }
    const QString trimmed = QString::fromUtf8(bytes).trimmed();
    if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('['))) {
        PresetImportResult j = fromJson(bytes, base);
        if (j.ok())
            return j;
    }
    return fromText(QString::fromUtf8(bytes), base);
}

} // namespace r6
