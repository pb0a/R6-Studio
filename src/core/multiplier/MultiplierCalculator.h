#pragma once

#include <QList>
#include <QString>

namespace r6 {

/// Calculates MouseSensitivityMultiplierUnit values.
///
/// Every mode follows from Ubisoft's formula  yaw = input x (multiplier x slider):
/// keeping (multiplier x slider x DPI) constant keeps the feel identical.
class MultiplierCalculator
{
public:
    enum class Mode {
        KeepFeelNewSlider,  ///< move the slider (e.g. to 50) and keep the same speed
        KeepFeelNewDpi,     ///< change mouse DPI and keep the same speed
        TargetCm360,        ///< reach a specific cm/360 (uses the community rotation constant)
        MeasuredCorrection, ///< Ubisoft's method: desired distance / measured distance
    };

    struct Input
    {
        int dpi = 800;
        double horizontal = 10;
        double vertical = 10;
        double multiplier = 0.02;
        Mode mode = Mode::KeepFeelNewSlider;
        int targetSlider = 50;     ///< KeepFeelNewSlider, MeasuredCorrection
        int newDpi = 1600;         ///< KeepFeelNewDpi
        double targetCm = 30.0;    ///< TargetCm360
        double desiredCm = 30.0;   ///< MeasuredCorrection
        double measuredCm = 31.0;  ///< MeasuredCorrection
    };

    struct Result
    {
        bool ok = false;
        QString error;
        double recommended = 0;      ///< rounded to 6 decimals (what the INI stores)
        double exact = 0;
        double currentMultiplier = 0;
        int dpi = 0;
        double horizontal = 0;
        double vertical = 0;
        double cmBefore = 0;
        double cmAfter = 0;
        double speedChangePercent = 0;
        QString explanation;
        QStringList warnings;
    };

    static Result calculate(const Input &in);
    static QString modeName(Mode m);

    /// Reference cases used to validate the implementation (shown in the UI and unit-tested).
    struct ReferenceCase
    {
        QString description;
        Input input;
        double expected;
        double tolerance;
        QString source;
    };
    static QList<ReferenceCase> referenceCases();
};

} // namespace r6
