#include "core/sensitivity/SensitivityMath.h"

#include <cmath>
#include <numbers>

namespace r6::sens {

double effectiveFactor(double slider, double multiplier) { return slider * multiplier; }

double degreesPerCount(double slider, double multiplier)
{
    return slider * (multiplier / kDefaultMultiplier) * kDegreesPerCountAtSlider1;
}

double inchesPer360(int dpi, double slider, double multiplier)
{
    const double dpc = degreesPerCount(slider, multiplier);
    if (dpi <= 0 || dpc <= 0)
        return 0;
    return 360.0 / (dpc * dpi);
}

double cmPer360(int dpi, double slider, double multiplier) { return inchesPer360(dpi, slider, multiplier) * kCmPerInch; }

double normalizedEdpi(int dpi, double slider, double multiplier) { return dpi * slider * (multiplier / kDefaultMultiplier); }

double speedRatio(int dpiA, double sliderA, double multA, int dpiB, double sliderB, double multB)
{
    const double a = dpiA * sliderA * multA;
    const double b = dpiB * sliderB * multB;
    return a > 0 ? b / a : 0;
}

double horizontalFov(double verticalFovDeg, double aspect)
{
    if (verticalFovDeg <= 0 || aspect <= 0)
        return 0;
    const double v = verticalFovDeg * std::numbers::pi / 180.0;
    return 2.0 * std::atan(std::tan(v / 2.0) * aspect) * 180.0 / std::numbers::pi;
}

double adsFactor(double adsSlider, double adsUnit) { return adsSlider * adsUnit; }

double adsSpeed(double adsSlider, double adsUnit, double fovFactor, double verticalFovDeg, double aspect)
{
    if (verticalFovDeg <= 0 || aspect <= 0)
        return 0;
    constexpr double toRad = std::numbers::pi / 180.0;
    double half = verticalFovDeg * toRad / 2.0;
    if (horizontalFov(verticalFovDeg, aspect) > 150.0)
        half = std::atan(std::tan(75.0 * toRad) / aspect);
    return adsFactor(adsSlider, adsUnit) * std::tan(fovFactor * half) / std::tan(half);
}

double roundTo(double v, int decimals)
{
    const double f = std::pow(10.0, decimals);
    return std::round(v * f) / f;
}

} // namespace r6::sens
