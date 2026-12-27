#pragma once

#include "core/ini/IniDiff.h"
#include "core/ini/SiegeKeys.h"

#include <QJsonObject>
#include <QString>
#include <array>
#include <optional>

namespace r6 {

class IniDocument;

/// A complete Rainbow Six Siege mouse configuration. Any field may be unknown.
struct SensitivityProfile
{
    std::optional<int> dpi;
    std::optional<double> horizontal;        ///< MouseYawSensitivity
    std::optional<double> vertical;          ///< MousePitchSensitivity
    std::optional<double> multiplier;        ///< MouseSensitivityMultiplierUnit
    std::optional<double> fov;               ///< in-game (vertical) FOV
    QString aspectRatio;                     ///< "16:9", empty if unknown
    std::optional<double> adsGlobal;         ///< ADSMouseSensitivityGlobal
    std::optional<bool> adsUseSpecific;      ///< ADSMouseUseSpecific
    std::array<std::optional<double>, kScopeCount> adsScopes{}; ///< per-zoom ADS sliders
    std::optional<double> adsMultiplier;     ///< ADSMouseMultiplierUnit
    std::optional<double> xFactorAiming;     ///< XFactorAiming
    std::optional<double> legacyAds;         ///< AimDownSightsMouse
    std::optional<double> overall;           ///< MouseSensitivity (Version=2 files); read and shown, never written

    bool hasHipfire() const { return horizontal.has_value(); }
    bool hasAnyAds() const;
    double multiplierOrDefault() const;
    double verticalOrHorizontal() const;

    /// Mouse travel for one full turn from the hip; nothing without a DPI and slider.
    std::optional<double> hipfireCm() const;
    /// The slider a scope uses: its own, or the one for every scope.
    std::optional<double> scopeSlider(int scope) const;
    /// Mouse travel for one full turn while aiming with a scope; also needs the field of view.
    std::optional<double> scopeCm(int scope) const;

    QJsonObject toJson() const;
    static SensitivityProfile fromJson(const QJsonObject &o);

    /// Reads the verified mouse keys from a GameSettings.ini. `fovSource` receives
    /// "Section/Key" if an FOV value was found in the file.
    static SensitivityProfile fromIni(const IniDocument &doc, QString *fovSource = nullptr);

    /// The INI values this profile defines (only known fields).
    /// Sliders are written as whole numbers, multipliers with 6 decimals, as the game stores them.
    QList<IniValue> toIniValues(bool includeAds = true) const;

    /// Clean "[INPUT]" snippet ready to paste into GameSettings.ini.
    QString toIniSnippet(const QString &title = QString()) const;
    /// Human-readable summary.
    QString toReadableText(const QString &title = QString()) const;

    static QString formatSlider(double v);
    static QString formatMultiplier(double v);
};

/// Parses "16:9" / "1.777" into width/height. Returns 0 if unknown.
double aspectRatioValue(const QString &aspect);

} // namespace r6
