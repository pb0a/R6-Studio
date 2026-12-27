#include "core/ini/SiegeKeys.h"

#include "core/ini/ScreenSettings.h"

#include <QHash>

namespace r6 {

QString categoryName(Category c)
{
    switch (c) {
    case Category::Graphics: return QStringLiteral("Graphics");
    case Category::Display: return QStringLiteral("Display");
    case Category::Resolution: return QStringLiteral("Resolution");
    case Category::Performance: return QStringLiteral("Performance");
    case Category::Audio: return QStringLiteral("Audio");
    case Category::Controls: return QStringLiteral("Controls");
    case Category::Mouse: return QStringLiteral("Mouse");
    case Category::Interface: return QStringLiteral("Interface");
    case Category::System: return QStringLiteral("System (PC-specific)");
    case Category::Other: return QStringLiteral("Other");
    }
    return QStringLiteral("Other");
}

QList<Category> allCategories()
{
    return {Category::Graphics, Category::Display, Category::Resolution, Category::Performance, Category::Audio,
            Category::Controls, Category::Mouse, Category::Interface, Category::System, Category::Other};
}

std::optional<Category> categoryFromName(const QString &name)
{
    for (Category c : allCategories())
        if (categoryName(c).compare(name, Qt::CaseInsensitive) == 0)
            return c;
    return std::nullopt;
}

const std::array<ScopeDef, kScopeCount> &scopes()
{
    // Field of view factors: Ubisoft's Y5S3 ADS model as used by the sensitivity calculators.
    // 8.0x is not published; it follows the 1.1 / magnification of the 5.0x and 12.0x scopes.
    static const std::array<ScopeDef, kScopeCount> s = {{
        {"1x", "1.0x", "ADSMouseSensitivity1x", 0.90},
        {"2.5x", "2.5x", "ADSMouseSensitivity2xHalf", 0.42},
        {"3.5x", "3.5x", "ADSMouseSensitivity4x", 0.30},
        {"5x", "5.0x", "ADSMouseSensitivity5x", 0.22},
        {"8x", "8.0x", "ADSMouseSensitivity8x", 0.1375},
    }};
    return s;
}

int scopeIndexForId(const QString &id, bool *older)
{
    if (older)
        *older = false;
    QString norm = id.trimmed().toLower();
    norm.remove(QLatin1Char(' '));
    if (norm.endsWith(QStringLiteral(".0x")))
        norm = norm.left(norm.size() - 3) + QLatin1Char('x');
    for (int i = 0; i < kScopeCount; ++i)
        if (norm == QLatin1String(scopes()[i].id) || norm == QString::fromLatin1(scopes()[i].iniKey).toLower())
            return i;
    static const QHash<QString, QString> oldNames{{QStringLiteral("4x"), QStringLiteral("3.5x")},
                                                  {QStringLiteral("adsmousesensitivity3xhalf"), QStringLiteral("3.5x")},
                                                  {QStringLiteral("12x"), QStringLiteral("8x")},
                                                  {QStringLiteral("adsmousesensitivity12x"), QStringLiteral("8x")}};
    const auto it = oldNames.constFind(norm);
    if (it == oldNames.cend())
        return -1;
    const int i = scopeIndexForId(*it);
    if (older)
        *older = true;
    return i;
}

bool isOldScopeKey(const QString &key)
{
    for (const char *device : {"ADSMouseSensitivity", "ADSGamepadSensitivity"})
        for (const char *scope : {"1xHalf", "2x", "3x", "3xHalf", "12x"})
            if (key.compare(QLatin1String(device) + QLatin1String(scope), Qt::CaseInsensitive) == 0)
                return true;
    return false;
}

QString readableKey(const QString &key)
{
    auto is = [&](const QString &k) { return key.compare(k, Qt::CaseInsensitive) == 0; };
    if (is(keys::Multiplier))
        return QStringLiteral("Mouse multiplier");
    if (is(keys::AdsGlobal))
        return QStringLiteral("Aiming down sights, every scope");
    if (is(keys::AdsUseSpecific))
        return QStringLiteral("Separate setting for each scope");
    if (is(keys::AdsMultiplier))
        return QStringLiteral("Aiming multiplier");
    if (is(QStringLiteral("YawSensitivity")))
        return QStringLiteral("Controller, horizontal");
    if (is(QStringLiteral("PitchSensitivity")))
        return QStringLiteral("Controller, vertical");
    if (is(QStringLiteral("ADSGamepadUseSpecific")))
        return QStringLiteral("Controller, a setting for each scope");
    if (is(QStringLiteral("NVReflex")))
        return QStringLiteral("NVIDIA Reflex");
    if (is(QStringLiteral("NVReflexIndicator")))
        return QStringLiteral("NVIDIA Reflex indicator");
    for (const ScopeDef &s : scopes()) {
        const QString mouseKey = QString::fromLatin1(s.iniKey);
        if (is(mouseKey))
            return QStringLiteral("%1 scope").arg(QString::fromLatin1(s.label));
        if (is(QString(mouseKey).replace(QLatin1String("Mouse"), QLatin1String("Gamepad"))))
            return QStringLiteral("%1 scope with a controller").arg(QString::fromLatin1(s.label));
    }
    if (const KeySpec *spec = findVerifiedKey(key))
        return spec->label;
    // Split "TAAScaling" into "TAA scaling": a word starts at a capital after a small letter or
    // digit, and at the last capital of a run of capitals.
    QString out;
    for (int i = 0; i < key.size(); ++i) {
        const QChar c = key[i];
        const bool nextLower = i + 1 < key.size() && key[i + 1].isLower();
        const bool start = i > 0 && !(i == 1 && nextLower && key[0].isUpper()) && c.isUpper() && (!key[i - 1].isUpper() || nextLower) && key[i - 1] != QLatin1Char('_');
        if (start)
            out += QLatin1Char(' ');
        out += c == QLatin1Char('_') ? QLatin1Char(' ') : (start && nextLower) ? c.toLower() : c;
    }
    return out;
}

QString readableValue(const QString &key, const QString &value)
{
    if (key.compare(keys::WindowMode, Qt::CaseInsensitive) == 0 || key.compare(keys::AspectRatio, Qt::CaseInsensitive) == 0) {
        bool ok = false;
        const int n = value.trimmed().toInt(&ok);
        const QString name = !ok ? QString() : key.compare(keys::WindowMode, Qt::CaseInsensitive) == 0 ? ScreenSettings::windowModeName(n) : ScreenSettings::aspectName(n);
        return name.isEmpty() ? value : name;
    }
    const KeySpec *spec = findVerifiedKey(key);
    if (spec && spec->kind == ValueKind::Boolean)
        return value.trimmed() == QLatin1String("0") ? QStringLiteral("Off") : QStringLiteral("On");
    bool number = false;
    value.toDouble(&number);
    if (!number || !value.contains(QLatin1Char('.')) || key.contains(QLatin1String("Multiplier"), Qt::CaseInsensitive)
        || key.compare(keys::XFactorAiming, Qt::CaseInsensitive) == 0)
        return value; // multipliers keep their six decimals, as in the game
    QString v = value;
    while (v.endsWith(QLatin1Char('0')))
        v.chop(1);
    if (v.endsWith(QLatin1Char('.')))
        v.chop(1);
    return v;
}

const QList<KeySpec> &verifiedKeys()
{
    static const QList<KeySpec> list = [] {
        const QString ubi2019 = QStringLiteral("Ubisoft - FOV and Input Sensitivity (2019)");
        const QString ubiY5S3 = QStringLiteral("Ubisoft - Guide to ADS sensitivity in Y5S3 (2020)");
        const QString community = QStringLiteral("Key name from shared GameSettings.ini files (community)");
        QList<KeySpec> l;
        l.append({keys::Input, keys::Yaw, QStringLiteral("Horizontal sensitivity"),
                  QStringLiteral("In-game horizontal (yaw) mouse sensitivity slider. Hipfire yaw = mouse input x (MouseSensitivityMultiplierUnit x this value)."),
                  Category::Mouse, ValueKind::Integer, 1, 100, QStringLiteral("50"), ubi2019 + QStringLiteral("; ") + community});
        l.append({keys::Input, keys::Pitch, QStringLiteral("Vertical sensitivity"),
                  QStringLiteral("In-game vertical (pitch) mouse sensitivity slider. Hipfire pitch = mouse input x (MouseSensitivityMultiplierUnit x this value)."),
                  Category::Mouse, ValueKind::Integer, 1, 100, QStringLiteral("50"), ubi2019 + QStringLiteral("; ") + community});
        l.append({keys::Input, keys::Multiplier, QStringLiteral("Mouse sensitivity multiplier"),
                  QStringLiteral("Scales both sensitivity sliders. Slider 50 x 0.02 = 1.0 (neutral). Lowering it and raising the sliders gives finer control at the same speed."),
                  Category::Mouse, ValueKind::Decimal, 0.000001, 0, QStringLiteral("0.020000"), ubi2019});
        l.append({keys::Input, keys::XFactorAiming, QStringLiteral("ADS factor (XFactorAiming)"),
                  QStringLiteral("Modifier used with the ADS sliders. If changed, the neutral ADS value becomes 1 / XFactorAiming instead of 50."),
                  Category::Mouse, ValueKind::Decimal, 0.000001, 0, QStringLiteral("0.020000"), ubi2019 + QStringLiteral("; ") + ubiY5S3});
        l.append({keys::Input, keys::LegacyAds, QStringLiteral("ADS sensitivity (legacy)"),
                  QStringLiteral("Pre-Y5S3 single ADS slider. Kept by the game for older settings."),
                  Category::Mouse, ValueKind::Integer, 1, 100, QStringLiteral("50"), ubi2019});
        l.append({keys::Input, keys::AdsUseSpecific, QStringLiteral("Per-zoom ADS (Advanced)"),
                  QStringLiteral("1 = use a separate ADS slider for every zoom level (Advanced mode); 0 = use the global ADS slider."),
                  Category::Mouse, ValueKind::Boolean, 0, 1, QString(), ubiY5S3 + QStringLiteral("; ") + community});
        l.append({keys::Input, keys::AdsGlobal, QStringLiteral("ADS sensitivity (global)"),
                  QStringLiteral("ADS slider used for every zoom level when per-zoom ADS is off. 50 is neutral relative to hipfire."),
                  Category::Mouse, ValueKind::Integer, 1, 200, QStringLiteral("50"), ubiY5S3 + QStringLiteral("; ") + community});
        for (const ScopeDef &s : scopes()) {
            l.append({keys::Input, QString::fromLatin1(s.iniKey), QStringLiteral("ADS sensitivity %1").arg(QString::fromLatin1(s.label)),
                      QStringLiteral("ADS slider for %1 zoom when per-zoom ADS is on. 50 is neutral relative to hipfire.").arg(QString::fromLatin1(s.label)),
                      Category::Mouse, ValueKind::Integer, 1, 200, QStringLiteral("50"), ubiY5S3 + QStringLiteral("; ") + community});
        }
        l.append({keys::Input, keys::AdsMultiplier, QStringLiteral("ADS multiplier"),
                  QStringLiteral("Scales all ADS sliders, like MouseSensitivityMultiplierUnit does for hipfire. Replaces a modified XFactorAiming."),
                  Category::Mouse, ValueKind::Decimal, 0.000001, 0, QStringLiteral("0.020000"), community});
        l.append({keys::Input, keys::Overall, QStringLiteral("Mouse sensitivity (overall)"),
                  QStringLiteral("Found in current GameSettings.ini files (Version=2) next to MouseYawSensitivity / MousePitchSensitivity. "
                                 "Ubisoft has not documented how it combines with them, so R6 STUDIO preserves it and never changes it automatically."),
                  Category::Mouse, ValueKind::Integer, 1, 0, QString(), QStringLiteral("Observed in GameSettings.ini (Version=2)")});
        l.append({keys::DisplaySettings, keys::Fov, QStringLiteral("Field of view"),
                  QStringLiteral("Default vertical field of view in degrees (the in-game FOV slider, 60-90). Hipfire sensitivity does not depend on it."),
                  Category::Display, ValueKind::Decimal, 60, 90, QString(),
                  QStringLiteral("Game's own comment in GameSettings.ini; range from ") + ubi2019});
        const QString gameComment = QStringLiteral("Game's own comment in GameSettings.ini");
        l.append({keys::DisplaySettings, keys::ResolutionWidth, QStringLiteral("Resolution, width"),
                  QStringLiteral("Width of the picture in pixels. Siege only uses it in fullscreen; a borderless window always has the size of the screen. 0 lets the game choose."),
                  Category::Resolution, ValueKind::Integer, 0, 16384, QString(), gameComment});
        l.append({keys::DisplaySettings, keys::ResolutionHeight, QStringLiteral("Resolution, height"),
                  QStringLiteral("Height of the picture in pixels. Siege only uses it in fullscreen; a borderless window always has the size of the screen. 0 lets the game choose."),
                  Category::Resolution, ValueKind::Integer, 0, 16384, QString(), gameComment});
        l.append({keys::DisplaySettings, keys::WindowMode, QStringLiteral("Window"),
                  QStringLiteral("0 is fullscreen, 1 is a window and 2 is a borderless window."),
                  Category::Resolution, ValueKind::Integer, 0, 2, QString(), gameComment});
        l.append({keys::DisplaySettings, keys::AspectRatio, QStringLiteral("Aspect ratio"),
                  QStringLiteral("The shape of the picture, stretched to fill the screen. 0 follows the screen, 1 the resolution, "
                                 "2 is 5:4, 3 is 4:3, 4 is 3:2, 5 is 16:10, 6 is 5:3, 7 is 16:9, 8 is 19:10 and 9 is 21:9."),
                  Category::Resolution, ValueKind::Integer, 0, 9, QString(), gameComment + QStringLiteral("; order of the options from the game's menu (community)")});
        return l;
    }();
    return list;
}

const KeySpec *findVerifiedKey(const QString &key)
{
    for (const KeySpec &k : verifiedKeys())
        if (k.key.compare(key, Qt::CaseInsensitive) == 0)
            return &k;
    return nullptr;
}

Category categorize(const QString &section, const QString &key)
{
    if (const KeySpec *spec = findVerifiedKey(key))
        return spec->category;

    const QString k = key.toLower();
    const QString s = section.toUpper();
    auto sectionHas = [&](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (s.contains(QLatin1String(w)))
                return true;
        return false;
    };
    auto keyHas = [&](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (k.contains(QLatin1String(w)))
                return true;
        return false;
    };

    // Machine identity and file bookkeeping: never meaningful to copy to another file/PC.
    if (sectionHas({"GENERAL", "HARDWARE_INFO", "READ_ONLY"}) || k.startsWith(QLatin1String("gpu")))
        return Category::System;
    // Controller keys sit in [INPUT] next to the mouse keys; mouse keys always contain "Mouse".
    if (keyHas({"gamepad", "deadzone", "stick", "trigger", "rumble", "controller", "tiltboost"}))
        return Category::Controls;
    if (keyHas({"mouse"}))
        return Category::Mouse;
    if (keyHas({"sensitivity", "aimdownsights"}))
        return Category::Controls;
    if (keyHas({"resolution", "refreshrate", "aspectratio"}))
        return Category::Resolution;
    if (sectionHas({"AUDIO", "SOUND"}) || keyHas({"volume"}))
        return Category::Audio;
    if (sectionHas({"INPUT", "CONTROL", "GAMEPAD", "KEYBOARD", "BINDING"}))
        return Category::Controls;
    if (keyHas({"fps", "framerate", "vsync", "latency", "reflex", "buffer"}) || sectionHas({"HARDWARE", "PERFORMANCE"}))
        return Category::Performance;
    if (sectionHas({"DISPLAY", "WINDOW", "MONITOR"}) || keyHas({"fov", "brightness", "gamma", "windowmode"}))
        return Category::Display;
    if (sectionHas({"GRAPHIC", "QUALITY", "PRESET", "RENDER", "TEXTURE", "SHADOW", "LOD"}))
        return Category::Graphics;
    if (sectionHas({"GAMEPLAY", "HUD", "INTERFACE", "UI", "ONLINE", "ACCESSIB", "LANGUAGE", "SUBTITLE"}))
        return Category::Interface;
    return Category::Other;
}

} // namespace r6
