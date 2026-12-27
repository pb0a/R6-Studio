#pragma once

/// Rainbow Six Siege sensitivity maths.
///
/// Official (Ubisoft, "FOV and Input Sensitivity"):
///   Hipfire yaw   = mouse input x (MouseSensitivityMultiplierUnit x horizontal slider)
///   Hipfire pitch = mouse input x (MouseSensitivityMultiplierUnit x vertical slider)
///   Sliders are 1-100 (default 50), the multiplier defaults to 0.02, so 50 x 0.02 = 1.0 is neutral.
///   ADS is applied on top of hipfire; with a modified XFactorAiming the neutral ADS value is 1 / XFactorAiming.
///
/// Absolute rotation (degrees per mouse count) is not published by Ubisoft. R6 STUDIO uses the
/// widely used community-measured rate of 0.00572957795 degrees per count for slider 1 at
/// multiplier 0.02 (= 0.0001 rad), so cm/360 values are labelled as estimates. All *relative*
/// results (percent changes, multiplier conversions) follow from the official formula alone.
namespace r6::sens {

inline constexpr double kDefaultMultiplier = 0.02;
inline constexpr double kDefaultSlider = 50.0;
inline constexpr double kDegreesPerCountAtSlider1 = 0.00572957795130823; ///< at multiplier 0.02 (community-measured)
inline constexpr double kCmPerInch = 2.54;
inline constexpr int kSliderMin = 1;
inline constexpr int kSliderMax = 100;

/// Ubisoft's "effective" factor: slider x multiplier (1.0 = neutral 50 x 0.02).
double effectiveFactor(double slider, double multiplier);
/// Degrees turned per mouse count (estimate, see above).
double degreesPerCount(double slider, double multiplier);
double cmPer360(int dpi, double slider, double multiplier);
double inchesPer360(int dpi, double slider, double multiplier);
/// DPI x slider normalised to the default multiplier (0.02), comparable between players.
double normalizedEdpi(int dpi, double slider, double multiplier);
/// Relative speed of configuration B compared to A (1.10 = 10 % faster).
double speedRatio(int dpiA, double sliderA, double multA, int dpiB, double sliderB, double multB);
/// Horizontal FOV from Siege's (vertical) FOV setting and an aspect ratio (width/height).
double horizontalFov(double verticalFovDeg, double aspect);
/// ADS factor relative to neutral (1.0 = slider 50 with unit 0.02).
double adsFactor(double adsSlider, double adsUnit);
/// Turn speed while aiming relative to hipfire, Ubisoft's Y5S3 model: the ADS factor times how much the
/// scope magnifies, tan(scope FOV / 2) / tan(FOV / 2). `fovFactor` is ScopeDef::fovFactor. The game
/// never shows more than 150 degrees sideways, which matters on very wide screens.
double adsSpeed(double adsSlider, double adsUnit, double fovFactor, double verticalFovDeg, double aspect);

double roundTo(double v, int decimals);

} // namespace r6::sens
