#pragma once

#include "core/sensitivity/SensitivityProfile.h"

#include <QString>
#include <QStringList>

namespace r6 {

enum class Direction { Slower, SlightlySlower, Similar, SlightlyFaster, Faster, Custom };
enum class Strength { VerySubtle, Small, Moderate, Large };
enum class GenMethod { Auto, Multiplier, Sliders, Dpi };
enum class AdsMode { ScaleWithHipfire, KeepAdsSpeed };

struct GenerationRequest
{
    SensitivityProfile base;
    Direction direction = Direction::SlightlyFaster;
    Strength strength = Strength::Small;
    double customPercent = 0.0; ///< used when direction == Custom (-60 .. +150)
    GenMethod method = GenMethod::Auto;
    AdsMode adsMode = AdsMode::ScaleWithHipfire;
    int variant = 0;            ///< "Generate again" cycles through alternative ways to reach the target
};

struct GenerationResult
{
    bool ok = false;
    QString error;
    SensitivityProfile original;
    SensitivityProfile generated;
    double targetPercent = 0;           ///< requested change in turn speed
    double achievedPercent = 0;         ///< horizontal, after rounding to values the game accepts
    double achievedPercentVertical = 0;
    double originalCm = 0;
    double newCm = 0;
    QString strategy;
    QString explanation;
    QStringList notes;
    int variant = 0;
    int variantCount = 0;
    bool dpiChanged = false;
};

/// Deterministic sensitivity generator.
///
/// The requested direction and strength define a target change in turn speed
/// (e.g. "Slightly faster" + "Small" = +5 %). The generator then expresses that
/// target in game-valid values (whole-number sliders, 6-decimal multiplier, DPI
/// in mouse steps) using one of several strategies, and reports the speed change
/// it actually achieved. The same inputs always give the same output; "Generate
/// again" walks through the alternative strategies.
class SensitivityGenerator
{
public:
    static GenerationResult generate(const GenerationRequest &request);

    static double strengthPercent(Strength s);
    static double targetPercent(Direction d, Strength s, double customPercent);
    static QString directionName(Direction d);
    static QString strengthName(Strength s);
    static QString methodName(GenMethod m);
    static QString adsModeName(AdsMode m);
    /// Validates the inputs the generator needs; empty string = OK.
    static QString validateBase(const SensitivityProfile &p);
};

} // namespace r6
