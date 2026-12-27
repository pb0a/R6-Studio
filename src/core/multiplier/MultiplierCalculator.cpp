#include "core/multiplier/MultiplierCalculator.h"

#include "core/sensitivity/SensitivityMath.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {
QString m6(double v) { return QString::number(v, 'f', 6); }
QString num(double v, int prec = 2) { return QString::number(v, 'f', prec); }
} // namespace

QString MultiplierCalculator::modeName(Mode m)
{
    switch (m) {
    case Mode::KeepFeelNewSlider: return QStringLiteral("Keep feel, new slider");
    case Mode::KeepFeelNewDpi: return QStringLiteral("Keep feel, new DPI");
    case Mode::TargetCm360: return QStringLiteral("Target cm/360");
    case Mode::MeasuredCorrection: return QStringLiteral("Measured correction");
    }
    return {};
}

MultiplierCalculator::Result MultiplierCalculator::calculate(const Input &in)
{
    Result r;
    r.currentMultiplier = in.multiplier;
    if (in.dpi < 50 || in.dpi > 64000) {
        r.error = QStringLiteral("DPI must be between 50 and 64000.");
        return r;
    }
    if (in.horizontal <= 0 || in.horizontal > 100 || in.vertical <= 0 || in.vertical > 100) {
        r.error = QStringLiteral("Sensitivity sliders must be between 1 and 100.");
        return r;
    }
    if (in.multiplier <= 0) {
        r.error = QStringLiteral("The current multiplier must be greater than 0.");
        return r;
    }

    r.dpi = in.dpi;
    r.horizontal = in.horizontal;
    r.vertical = in.vertical;
    const double currentFactor = in.horizontal * in.multiplier; // Ubisoft: slider x multiplier
    QStringList ex;
    ex << QStringLiteral("Siege hipfire: yaw = mouse input x (multiplier x slider)  [Ubisoft]");
    ex << QStringLiteral("Current factor: %1 x %2 = %3").arg(num(in.horizontal, 0), m6(in.multiplier), QString::number(currentFactor, 'f', 6));

    switch (in.mode) {
    case Mode::KeepFeelNewSlider: {
        if (in.targetSlider < 1 || in.targetSlider > 100) {
            r.error = QStringLiteral("The new slider value must be between 1 and 100.");
            return r;
        }
        r.exact = currentFactor / in.targetSlider;
        r.horizontal = in.targetSlider;
        r.vertical = std::clamp(std::round(in.vertical * in.targetSlider / in.horizontal), 1.0, 100.0);
        ex << QStringLiteral("New multiplier = current factor / new slider = %1 / %2 = %3")
                  .arg(QString::number(currentFactor, 'f', 6)).arg(in.targetSlider).arg(QString::number(r.exact, 'f', 8));
        ex << QStringLiteral("Vertical slider keeps your ratio: %1 x %2 / %3 = %4 (rounded)")
                  .arg(num(in.vertical, 0)).arg(in.targetSlider).arg(num(in.horizontal, 0)).arg(num(r.vertical, 0));
        break;
    }
    case Mode::KeepFeelNewDpi: {
        if (in.newDpi < 50 || in.newDpi > 64000) {
            r.error = QStringLiteral("The new DPI must be between 50 and 64000.");
            return r;
        }
        r.exact = in.multiplier * double(in.dpi) / double(in.newDpi);
        r.dpi = in.newDpi;
        ex << QStringLiteral("Speed is proportional to DPI x slider x multiplier, so:");
        ex << QStringLiteral("New multiplier = %1 x %2 / %3 = %4").arg(m6(in.multiplier)).arg(in.dpi).arg(in.newDpi).arg(QString::number(r.exact, 'f', 8));
        break;
    }
    case Mode::TargetCm360: {
        if (in.targetCm <= 0.5 || in.targetCm > 500) {
            r.error = QStringLiteral("Enter a target between 0.5 and 500 cm/360.");
            return r;
        }
        // cm/360 = 360 x 2.54 / (DPI x slider x (mult/0.02) x 0.00572958)
        r.exact = 360.0 * sens::kCmPerInch * sens::kDefaultMultiplier
                  / (in.dpi * in.targetCm * in.horizontal * sens::kDegreesPerCountAtSlider1);
        ex << QStringLiteral("cm/360 = 914.4 / (DPI x slider x (multiplier / 0.02) x 0.00572958)");
        ex << QStringLiteral("Multiplier = 914.4 x 0.02 / (%1 x %2 x %3 x 0.00572958) = %4")
                  .arg(in.dpi).arg(num(in.targetCm)).arg(num(in.horizontal, 0)).arg(QString::number(r.exact, 'f', 8));
        r.warnings << QStringLiteral("cm/360 uses the community-measured rotation rate (0.00572958 deg/count at slider 1, multiplier 0.02); "
                                     "Ubisoft does not publish an absolute value. Verify with a quick 360 test in game.");
        break;
    }
    case Mode::MeasuredCorrection: {
        if (in.desiredCm <= 0 || in.measuredCm <= 0) {
            r.error = QStringLiteral("Enter both the desired and the measured distance.");
            return r;
        }
        if (in.targetSlider < 1 || in.targetSlider > 100) {
            r.error = QStringLiteral("The slider value must be between 1 and 100.");
            return r;
        }
        // A longer measured 360 distance means the sensitivity is too low, so the factor grows by
        // measured/desired. (Ubisoft's 2019 example multiplies by desired/measured, which moves the
        // result the wrong way; its slider conversion step is still used and unit-tested.)
        const double correction = in.measuredCm / in.desiredCm;
        r.exact = currentFactor * correction / in.targetSlider;
        r.horizontal = in.targetSlider;
        r.vertical = std::clamp(std::round(in.vertical * in.targetSlider / in.horizontal), 1.0, 100.0);
        r.warnings << QStringLiteral("Ubisoft's 2019 guide divides desired by measured; that makes a too-slow setup even slower. "
                                     "R6 STUDIO uses measured / desired so the result reaches your desired distance.");
        ex << QStringLiteral("Measured method: correction = measured / desired = %1 / %2 = %3")
                  .arg(num(in.measuredCm)).arg(num(in.desiredCm)).arg(QString::number(correction, 'f', 4));
        ex << QStringLiteral("New multiplier = (%1 x %2) x %3 / %4 = %5")
                  .arg(num(in.horizontal, 0), m6(in.multiplier)).arg(QString::number(correction, 'f', 4)).arg(in.targetSlider)
                  .arg(QString::number(r.exact, 'f', 8));
        break;
    }
    }

    r.recommended = sens::roundTo(r.exact, 6);
    if (r.recommended <= 0) {
        r.error = QStringLiteral("The result is too small to store with 6 decimals. Use a higher slider value.");
        return r;
    }
    ex << QStringLiteral("Stored with 6 decimals as in GameSettings.ini: MouseSensitivityMultiplierUnit=%1").arg(m6(r.recommended));
    r.cmBefore = sens::cmPer360(in.dpi, in.horizontal, in.multiplier);
    r.cmAfter = sens::cmPer360(r.dpi, r.horizontal, r.recommended);
    r.speedChangePercent = (sens::speedRatio(in.dpi, in.horizontal, in.multiplier, r.dpi, r.horizontal, r.recommended) - 1.0) * 100.0;
    if (r.recommended < 0.0005)
        r.warnings << QStringLiteral("Very small multipliers lose precision at 6 decimals; consider a higher slider value.");
    if (r.recommended > 0.2)
        r.warnings << QStringLiteral("This multiplier is unusually large (default is 0.02).");
    r.explanation = ex.join(QLatin1Char('\n'));
    r.ok = true;
    return r;
}

QList<MultiplierCalculator::ReferenceCase> MultiplierCalculator::referenceCases()
{
    QList<ReferenceCase> list;
    {
        // Ubisoft's published conversion step: a factor of 0.1936 expressed at slider 50 = 0.003872.
        Input in;
        in.dpi = 800; in.horizontal = 10; in.vertical = 10; in.multiplier = 0.01936;
        in.mode = Mode::KeepFeelNewSlider; in.targetSlider = 50;
        list.append({QStringLiteral("Ubisoft example step: factor 0.1936 moved to slider 50"), in, 0.003872, 1e-9,
                     QStringLiteral("Ubisoft - FOV and Input Sensitivity (0.1936 / 50 = 0.003872)")});
    }
    {
        // Physically correct measured correction: 31 cm measured, 30 cm wanted -> factor x 31/30.
        Input in;
        in.dpi = 800; in.horizontal = 10; in.vertical = 10; in.multiplier = 0.02;
        in.mode = Mode::MeasuredCorrection; in.desiredCm = 30; in.measuredCm = 31; in.targetSlider = 50;
        list.append({QStringLiteral("Measured 31 cm, want 30 cm (slider 10 x 0.02 -> slider 50)"), in, 0.2 * 31.0 / 30.0 / 50.0, 1e-6,
                     QStringLiteral("cm/360 is inversely proportional to multiplier x slider")});
    }
    {
        Input in;
        in.dpi = 800; in.horizontal = 10; in.vertical = 10; in.multiplier = 0.02;
        in.mode = Mode::KeepFeelNewSlider; in.targetSlider = 50;
        list.append({QStringLiteral("Slider 10 at 0.02 moved to slider 50 (same feel)"), in, 0.004, 1e-9,
                     QStringLiteral("Ubisoft formula: 10 x 0.02 = 50 x 0.004")});
    }
    {
        Input in;
        in.dpi = 400; in.horizontal = 90; in.vertical = 90; in.multiplier = 0.002;
        in.mode = Mode::KeepFeelNewSlider; in.targetSlider = 9;
        list.append({QStringLiteral("Slider 90 at 0.002 equals slider 9 at 0.02"), in, 0.02, 1e-9,
                     QStringLiteral("Ubisoft formula: 90 x 0.002 = 9 x 0.02")});
    }
    {
        Input in;
        in.dpi = 400; in.horizontal = 12; in.vertical = 12; in.multiplier = 0.02;
        in.mode = Mode::KeepFeelNewDpi; in.newDpi = 800;
        list.append({QStringLiteral("400 DPI -> 800 DPI keeps feel with half the multiplier"), in, 0.01, 1e-9,
                     QStringLiteral("Speed proportional to DPI x slider x multiplier")});
    }
    {
        Input in;
        in.dpi = 800; in.horizontal = 10; in.vertical = 10; in.multiplier = 0.02;
        in.mode = Mode::TargetCm360; in.targetCm = 19.949;
        list.append({QStringLiteral("800 DPI, slider 10: 19.95 cm/360 corresponds to multiplier 0.02"), in, 0.02, 0.000002,
                     QStringLiteral("Community rotation constant 0.00572958 deg/count")});
    }
    return list;
}

} // namespace r6
