#include "core/sensitivity/SensitivityProfile.h"

#include "core/ini/IniDocument.h"
#include "core/ini/ScreenSettings.h"
#include "core/sensitivity/SensitivityMath.h"

#include <QJsonValue>
#include <QStringList>
#include <cmath>

namespace r6 {

namespace {

void putOpt(QJsonObject &o, const char *key, const std::optional<double> &v)
{
    o.insert(QLatin1String(key), v ? QJsonValue(*v) : QJsonValue(QJsonValue::Null));
}

std::optional<double> getOpt(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isDouble())
        return v.toDouble();
    if (v.isString()) {
        bool ok = false;
        const double d = v.toString().toDouble(&ok);
        if (ok)
            return d;
    }
    return std::nullopt;
}

std::optional<double> iniNumber(const IniDocument &doc, const QString &key)
{
    auto v = doc.value(keys::Input, key);
    if (!v)
        v = doc.findValue(key);
    if (!v)
        return std::nullopt;
    bool ok = false;
    const double d = v->trimmed().toDouble(&ok);
    return ok ? std::optional<double>(d) : std::nullopt;
}

} // namespace

bool SensitivityProfile::hasAnyAds() const
{
    if (adsGlobal || legacyAds)
        return true;
    for (const auto &s : adsScopes)
        if (s)
            return true;
    return false;
}

double SensitivityProfile::multiplierOrDefault() const { return multiplier.value_or(sens::kDefaultMultiplier); }

double SensitivityProfile::verticalOrHorizontal() const { return vertical.value_or(horizontal.value_or(0)); }

std::optional<double> SensitivityProfile::hipfireCm() const
{
    if (!dpi || !horizontal || *dpi <= 0 || *horizontal <= 0)
        return std::nullopt;
    return sens::cmPer360(*dpi, *horizontal, multiplierOrDefault());
}

std::optional<double> SensitivityProfile::scopeSlider(int scope) const
{
    return adsUseSpecific.value_or(adsScopes[scope].has_value()) ? adsScopes[scope] : adsGlobal;
}

std::optional<double> SensitivityProfile::scopeCm(int scope) const
{
    const auto hip = hipfireCm();
    const auto slider = scopeSlider(scope);
    if (!hip || !slider || !fov)
        return std::nullopt;
    const double aspect = aspectRatioValue(aspectRatio);
    const double unit = adsMultiplier.value_or(xFactorAiming.value_or(sens::kDefaultMultiplier));
    const double speed = sens::adsSpeed(*slider, unit, scopes()[scope].fovFactor, *fov, aspect > 0 ? aspect : 16.0 / 9.0);
    return speed > 0 ? std::optional<double>(*hip / speed) : std::nullopt;
}

QJsonObject SensitivityProfile::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("dpi"), dpi ? QJsonValue(*dpi) : QJsonValue(QJsonValue::Null));
    putOpt(o, "horizontal", horizontal);
    putOpt(o, "vertical", vertical);
    putOpt(o, "multiplier", multiplier);
    putOpt(o, "fov", fov);
    o.insert(QStringLiteral("aspectRatio"), aspectRatio.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(aspectRatio));
    putOpt(o, "adsGlobal", adsGlobal);
    o.insert(QStringLiteral("adsUseSpecific"), adsUseSpecific ? QJsonValue(*adsUseSpecific) : QJsonValue(QJsonValue::Null));
    QJsonObject scopesObj;
    for (int i = 0; i < kScopeCount; ++i)
        if (adsScopes[i])
            scopesObj.insert(QLatin1String(scopes()[i].id), *adsScopes[i]);
    o.insert(QStringLiteral("ads"), scopesObj.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(scopesObj));
    putOpt(o, "adsMultiplier", adsMultiplier);
    putOpt(o, "xFactorAiming", xFactorAiming);
    putOpt(o, "legacyAds", legacyAds);
    if (overall)
        o.insert(QStringLiteral("overall"), *overall);
    return o;
}

SensitivityProfile SensitivityProfile::fromJson(const QJsonObject &o)
{
    SensitivityProfile p;
    if (const auto d = getOpt(o, "dpi"))
        p.dpi = static_cast<int>(std::lround(*d));
    p.horizontal = getOpt(o, "horizontal");
    p.vertical = getOpt(o, "vertical");
    p.multiplier = getOpt(o, "multiplier");
    p.fov = getOpt(o, "fov");
    p.aspectRatio = o.value(QStringLiteral("aspectRatio")).toString();
    p.adsGlobal = getOpt(o, "adsGlobal");
    const QJsonValue spec = o.value(QStringLiteral("adsUseSpecific"));
    if (spec.isBool())
        p.adsUseSpecific = spec.toBool();
    else if (spec.isDouble())
        p.adsUseSpecific = spec.toInt() != 0;
    const QJsonObject adsObj = o.value(QStringLiteral("ads")).toObject();
    for (auto it = adsObj.begin(); it != adsObj.end(); ++it) {
        bool older = false;
        const int idx = scopeIndexForId(it.key(), &older);
        if (idx >= 0 && !(older && p.adsScopes[idx]) && (it.value().isDouble() || it.value().isString())) {
            bool ok = true;
            const double d = it.value().isDouble() ? it.value().toDouble() : it.value().toString().toDouble(&ok);
            if (ok)
                p.adsScopes[idx] = d;
        }
    }
    p.adsMultiplier = getOpt(o, "adsMultiplier");
    p.xFactorAiming = getOpt(o, "xFactorAiming");
    p.legacyAds = getOpt(o, "legacyAds");
    p.overall = getOpt(o, "overall");
    return p;
}

SensitivityProfile SensitivityProfile::fromIni(const IniDocument &doc, QString *fovSource)
{
    SensitivityProfile p;
    p.horizontal = iniNumber(doc, keys::Yaw);
    p.vertical = iniNumber(doc, keys::Pitch);
    p.multiplier = iniNumber(doc, keys::Multiplier);
    p.xFactorAiming = iniNumber(doc, keys::XFactorAiming);
    p.legacyAds = iniNumber(doc, keys::LegacyAds);
    p.adsGlobal = iniNumber(doc, keys::AdsGlobal);
    p.adsMultiplier = iniNumber(doc, keys::AdsMultiplier);
    p.overall = iniNumber(doc, keys::Overall);
    if (const auto s = iniNumber(doc, keys::AdsUseSpecific))
        p.adsUseSpecific = *s != 0;
    for (int i = 0; i < kScopeCount; ++i)
        p.adsScopes[i] = iniNumber(doc, QString::fromLatin1(scopes()[i].iniKey));
    if (const auto a = ScreenSettings::fromIni(doc).aspect; a && *a >= ScreenSettings::FirstRatio)
        p.aspectRatio = ScreenSettings::aspectName(*a);

    // FOV: DefaultFOV (documented by the game's own comment); otherwise any "FOV" key in the in-game range.
    if (const auto fov = iniNumber(doc, keys::Fov); fov && *fov >= 60.0 && *fov <= 90.0) {
        p.fov = *fov;
        if (fovSource)
            *fovSource = doc.canonicalSection(keys::DisplaySettings) + QLatin1Char('/') + keys::Fov;
        return p;
    }
    for (const auto &e : doc.entries()) {
        if (!e.key.contains(QStringLiteral("fov"), Qt::CaseInsensitive))
            continue;
        bool ok = false;
        const double d = e.value.toDouble(&ok);
        if (ok && d >= 60.0 && d <= 90.0) {
            p.fov = d;
            if (fovSource)
                *fovSource = e.section + QLatin1Char('/') + e.key;
            break;
        }
    }
    return p;
}

QString SensitivityProfile::formatSlider(double v)
{
    return QString::number(static_cast<long long>(std::llround(v)));
}

QString SensitivityProfile::formatMultiplier(double v) { return QString::number(v, 'f', 6); }

QList<IniValue> SensitivityProfile::toIniValues(bool includeAds) const
{
    QList<IniValue> out;
    const QString s = keys::Input;
    if (horizontal)
        out.append({s, keys::Yaw, formatSlider(*horizontal)});
    if (vertical)
        out.append({s, keys::Pitch, formatSlider(*vertical)});
    if (multiplier)
        out.append({s, keys::Multiplier, formatMultiplier(*multiplier)});
    if (fov)
        out.append({keys::DisplaySettings, keys::Fov, QString::number(*fov, 'f', 6)});
    if (const auto aspect = ScreenSettings::aspectFor(aspectRatio))
        out.append({keys::DisplaySettings, keys::AspectRatio, QString::number(*aspect)});
    if (!includeAds)
        return out;
    if (xFactorAiming)
        out.append({s, keys::XFactorAiming, formatMultiplier(*xFactorAiming)});
    bool anyScope = false;
    for (const auto &sc : adsScopes)
        anyScope |= sc.has_value();
    if (adsUseSpecific)
        out.append({s, keys::AdsUseSpecific, *adsUseSpecific ? QStringLiteral("1") : QStringLiteral("0")});
    else if (anyScope)
        out.append({s, keys::AdsUseSpecific, QStringLiteral("1")});
    if (adsGlobal)
        out.append({s, keys::AdsGlobal, formatSlider(*adsGlobal)});
    for (int i = 0; i < kScopeCount; ++i)
        if (adsScopes[i])
            out.append({s, QString::fromLatin1(scopes()[i].iniKey), formatSlider(*adsScopes[i])});
    if (adsMultiplier)
        out.append({s, keys::AdsMultiplier, formatMultiplier(*adsMultiplier)});
    return out;
}

QString SensitivityProfile::toIniSnippet(const QString &title) const
{
    QStringList lines;
    if (!title.isEmpty())
        lines << QStringLiteral("; %1").arg(title);
    if (dpi)
        lines << QStringLiteral("; Mouse DPI: %1 (set in your mouse software, not in this file)").arg(*dpi);
    if (horizontal && dpi)
        lines << QStringLiteral("; Hipfire: %1 cm/360").arg(sens::cmPer360(*dpi, *horizontal, multiplierOrDefault()), 0, 'f', 2);
    for (int i = 0; i < kScopeCount; ++i)
        if (const auto cm = scopeCm(i))
            lines << QStringLiteral("; %1 scope: %2 cm/360").arg(QString::fromLatin1(scopes()[i].label)).arg(*cm, 0, 'f', 2);
    // Group by section in order of appearance ([INPUT] first, then [DISPLAY_SETTINGS] for FOV).
    QStringList sectionOrder;
    const QList<IniValue> values = toIniValues(true);
    for (const IniValue &v : values)
        if (!sectionOrder.contains(v.section))
            sectionOrder << v.section;
    for (const QString &sec : sectionOrder) {
        lines << QStringLiteral("[%1]").arg(sec);
        for (const IniValue &v : values)
            if (v.section == sec)
                lines << v.key + QLatin1Char('=') + v.value;
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString SensitivityProfile::toReadableText(const QString &title) const
{
    auto opt = [](const std::optional<double> &v, int prec = 0) {
        return v ? QString::number(*v, 'f', prec) : QStringLiteral("Unknown");
    };
    QStringList l;
    if (!title.isEmpty())
        l << title;
    l << QStringLiteral("DPI: %1").arg(dpi ? QString::number(*dpi) : QStringLiteral("Unknown"));
    l << QStringLiteral("Horizontal sensitivity: %1").arg(opt(horizontal, horizontal && std::fmod(*horizontal, 1.0) != 0 ? 1 : 0));
    l << QStringLiteral("Vertical sensitivity: %1").arg(opt(vertical, vertical && std::fmod(*vertical, 1.0) != 0 ? 1 : 0));
    l << QStringLiteral("Mouse multiplier: %1").arg(multiplier ? formatMultiplier(*multiplier) : QStringLiteral("Unknown"));
    if (fov)
        l << QStringLiteral("FOV: %1").arg(*fov, 0, 'f', 0);
    if (!aspectRatio.isEmpty())
        l << QStringLiteral("Aspect ratio: %1").arg(aspectRatio);
    if (adsGlobal)
        l << QStringLiteral("ADS (global): %1").arg(*adsGlobal, 0, 'f', 0);
    QStringList scopeParts;
    for (int i = 0; i < kScopeCount; ++i)
        if (adsScopes[i])
            scopeParts << QStringLiteral("%1 %2").arg(QString::fromLatin1(scopes()[i].label)).arg(*adsScopes[i], 0, 'g', 4);
    if (!scopeParts.isEmpty())
        l << QStringLiteral("ADS per zoom: %1").arg(scopeParts.join(QStringLiteral(", ")));
    if (adsMultiplier)
        l << QStringLiteral("ADS multiplier: %1").arg(formatMultiplier(*adsMultiplier));
    if (dpi && horizontal)
        l << QStringLiteral("Hipfire cm/360: %1 (estimate)").arg(sens::cmPer360(*dpi, *horizontal, multiplierOrDefault()), 0, 'f', 2);
    QStringList scopeCms;
    for (int i = 0; i < kScopeCount; ++i)
        if (const auto cm = scopeCm(i))
            scopeCms << QStringLiteral("%1 %2").arg(QString::fromLatin1(scopes()[i].label)).arg(*cm, 0, 'f', 2);
    if (!scopeCms.isEmpty())
        l << QStringLiteral("ADS cm/360: %1 (estimate)").arg(scopeCms.join(QStringLiteral(", ")));
    return l.join(QLatin1Char('\n'));
}

double aspectRatioValue(const QString &aspect)
{
    const QString a = aspect.trimmed();
    if (a.isEmpty())
        return 0;
    const int colon = a.indexOf(QLatin1Char(':'));
    if (colon > 0) {
        const double w = a.left(colon).toDouble();
        const double h = a.mid(colon + 1).toDouble();
        return h > 0 ? w / h : 0;
    }
    return a.toDouble();
}

} // namespace r6
