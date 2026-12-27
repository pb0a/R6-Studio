#include "core/sensitivity/SensitivityGenerator.h"

#include "core/sensitivity/SensitivityMath.h"

#include <QList>
#include <algorithm>
#include <cmath>

namespace r6 {

namespace {

enum class Strategy { MultiplierOnly, SlidersOnly, SlidersFineMultiplier, AltSlider, PrecisionSlider50, DpiOnly, DpiSwap };

struct Candidate
{
    Strategy strategy;
    int dpi;
    double h;
    double v;
    double m;
};

double clampSlider(double v) { return std::clamp(std::round(v), double(sens::kSliderMin), double(sens::kSliderMax)); }

double nudgedSlider(double base, double k)
{
    double s = clampSlider(base * k);
    const double rb = clampSlider(base);
    if (k > 1.0 && s <= rb)
        s = std::min(rb + 1, double(sens::kSliderMax));
    else if (k < 1.0 && s >= rb)
        s = std::max(rb - 1, double(sens::kSliderMin));
    return s;
}

int roundDpi(double dpi, int step) { return std::max(step, int(std::lround(dpi / step)) * step); }

QString pct(double p) { return QStringLiteral("%1%2%").arg(p >= 0 ? QStringLiteral("+") : QString()).arg(p, 0, 'f', 1); }

QList<Strategy> strategiesFor(GenMethod method, bool similar)
{
    switch (method) {
    case GenMethod::Multiplier:
        return similar ? QList<Strategy>{Strategy::PrecisionSlider50, Strategy::AltSlider}
                       : QList<Strategy>{Strategy::MultiplierOnly, Strategy::SlidersFineMultiplier, Strategy::PrecisionSlider50};
    case GenMethod::Sliders:
        return similar ? QList<Strategy>{Strategy::AltSlider, Strategy::PrecisionSlider50}
                       : QList<Strategy>{Strategy::SlidersOnly, Strategy::SlidersFineMultiplier};
    case GenMethod::Dpi:
        return similar ? QList<Strategy>{Strategy::DpiSwap} : QList<Strategy>{Strategy::DpiOnly, Strategy::DpiSwap};
    case GenMethod::Auto:
    default:
        return similar ? QList<Strategy>{Strategy::PrecisionSlider50, Strategy::DpiSwap, Strategy::AltSlider}
                       : QList<Strategy>{Strategy::MultiplierOnly, Strategy::SlidersOnly, Strategy::SlidersFineMultiplier,
                                         Strategy::PrecisionSlider50, Strategy::DpiOnly, Strategy::DpiSwap};
    }
}

Candidate build(Strategy s, int D, double H, double V, double M, double k)
{
    Candidate c{s, D, H, V, M};
    switch (s) {
    case Strategy::MultiplierOnly:
        c.m = sens::roundTo(M * k, 6);
        break;
    case Strategy::SlidersOnly: {
        c.h = nudgedSlider(H, k);
        c.v = clampSlider(V * (c.h / H));
        break;
    }
    case Strategy::SlidersFineMultiplier: {
        c.h = nudgedSlider(H, k);
        c.v = clampSlider(V * (c.h / H));
        c.m = sens::roundTo(M * k * H / c.h, 6);
        break;
    }
    case Strategy::AltSlider: {
        c.h = (H * 2.0 <= sens::kSliderMax) ? clampSlider(H * 2.0) : clampSlider(H / 2.0);
        c.v = clampSlider(V * (c.h / H));
        c.m = sens::roundTo(M * k * H / c.h, 6);
        break;
    }
    case Strategy::PrecisionSlider50:
        c.h = sens::kDefaultSlider;
        c.v = clampSlider(sens::kDefaultSlider * V / H);
        c.m = sens::roundTo(M * k * H / sens::kDefaultSlider, 6);
        break;
    case Strategy::DpiOnly: {
        int d = roundDpi(D * k, 50);
        if (d == D)
            d = roundDpi(D * k, 10);
        if (d == D && k != 1.0)
            d = D + (k > 1.0 ? 10 : -10);
        c.dpi = std::max(50, d);
        break;
    }
    case Strategy::DpiSwap: {
        const int d = D <= 800 ? D * 2 : std::max(50, D / 2);
        c.dpi = d;
        c.m = sens::roundTo(M * k * double(D) / double(d), 6);
        break;
    }
    }
    return c;
}

QString strategyName(Strategy s)
{
    switch (s) {
    case Strategy::MultiplierOnly: return QStringLiteral("Multiplier adjustment");
    case Strategy::SlidersOnly: return QStringLiteral("In-game slider adjustment");
    case Strategy::SlidersFineMultiplier: return QStringLiteral("Sliders + fine multiplier");
    case Strategy::AltSlider: return QStringLiteral("Alternative slider scale");
    case Strategy::PrecisionSlider50: return QStringLiteral("Precision setup (slider 50)");
    case Strategy::DpiOnly: return QStringLiteral("DPI adjustment");
    case Strategy::DpiSwap: return QStringLiteral("DPI change with multiplier compensation");
    }
    return {};
}

} // namespace

double SensitivityGenerator::strengthPercent(Strength s)
{
    switch (s) {
    case Strength::VerySubtle: return 2.0;
    case Strength::Small: return 5.0;
    case Strength::Moderate: return 10.0;
    case Strength::Large: return 20.0;
    }
    return 5.0;
}

double SensitivityGenerator::targetPercent(Direction d, Strength s, double customPercent)
{
    const double p = strengthPercent(s);
    switch (d) {
    case Direction::Slower: return -2.0 * p;
    case Direction::SlightlySlower: return -p;
    case Direction::Similar: return 0.0;
    case Direction::SlightlyFaster: return p;
    case Direction::Faster: return 2.0 * p;
    case Direction::Custom: return std::clamp(customPercent, -60.0, 150.0);
    }
    return 0.0;
}

QString SensitivityGenerator::directionName(Direction d)
{
    switch (d) {
    case Direction::Slower: return QStringLiteral("Slower");
    case Direction::SlightlySlower: return QStringLiteral("Slightly Slower");
    case Direction::Similar: return QStringLiteral("Similar");
    case Direction::SlightlyFaster: return QStringLiteral("Slightly Faster");
    case Direction::Faster: return QStringLiteral("Faster");
    case Direction::Custom: return QStringLiteral("Custom");
    }
    return {};
}

QString SensitivityGenerator::strengthName(Strength s)
{
    switch (s) {
    case Strength::VerySubtle: return QStringLiteral("Very subtle");
    case Strength::Small: return QStringLiteral("Small");
    case Strength::Moderate: return QStringLiteral("Moderate");
    case Strength::Large: return QStringLiteral("Larger");
    }
    return {};
}

QString SensitivityGenerator::methodName(GenMethod m)
{
    switch (m) {
    case GenMethod::Auto: return QStringLiteral("Automatic (all strategies)");
    case GenMethod::Multiplier: return QStringLiteral("Prefer multiplier");
    case GenMethod::Sliders: return QStringLiteral("Prefer in-game sliders");
    case GenMethod::Dpi: return QStringLiteral("Prefer DPI");
    }
    return {};
}

QString SensitivityGenerator::adsModeName(AdsMode m)
{
    return m == AdsMode::ScaleWithHipfire ? QStringLiteral("Scale ADS with hipfire") : QStringLiteral("Keep ADS speed unchanged");
}

QString SensitivityGenerator::validateBase(const SensitivityProfile &p)
{
    if (!p.dpi || *p.dpi < 50 || *p.dpi > 64000)
        return QStringLiteral("Enter your mouse DPI (50-64000).");
    if (!p.horizontal || *p.horizontal <= 0 || *p.horizontal > sens::kSliderMax)
        return QStringLiteral("Enter your horizontal sensitivity (1-100).");
    if (p.vertical && (*p.vertical <= 0 || *p.vertical > sens::kSliderMax))
        return QStringLiteral("Vertical sensitivity must be between 1 and 100.");
    if (p.multiplier && *p.multiplier <= 0)
        return QStringLiteral("The mouse multiplier must be greater than 0.");
    return {};
}

GenerationResult SensitivityGenerator::generate(const GenerationRequest &req)
{
    GenerationResult r;
    r.original = req.base;
    r.error = validateBase(req.base);
    if (!r.error.isEmpty())
        return r;

    const int D = *req.base.dpi;
    const double H = *req.base.horizontal;
    const double V = req.base.verticalOrHorizontal();
    const double M = req.base.multiplierOrDefault();
    r.targetPercent = targetPercent(req.direction, req.strength, req.customPercent);
    const double k = 1.0 + r.targetPercent / 100.0;
    const bool similar = std::abs(r.targetPercent) < 1e-9;

    // Build all candidates for this method; drop invalid, duplicate and no-op ones.
    QList<Candidate> candidates;
    for (Strategy s : strategiesFor(req.method, similar)) {
        const Candidate c = build(s, D, H, V, M, k);
        if (c.m <= 0 || c.h < sens::kSliderMin || c.dpi < 50)
            continue;
        const bool same = c.dpi == D && std::abs(c.h - H) < 1e-9 && std::abs(c.v - V) < 1e-9 && std::abs(c.m - M) < 1e-12;
        if (same)
            continue;
        const double achieved = (sens::speedRatio(D, H, M, c.dpi, c.h, c.m) - 1.0) * 100.0;
        const double tolerance = std::max(2.0, std::abs(r.targetPercent) * 0.5);
        if (std::abs(achieved - r.targetPercent) > tolerance)
            continue; // slider limits make this strategy miss the target badly
        bool duplicate = false;
        for (const Candidate &o : candidates)
            duplicate |= o.dpi == c.dpi && o.h == c.h && o.v == c.v && std::abs(o.m - c.m) < 1e-12;
        if (!duplicate)
            candidates.append(c);
    }

    if (candidates.isEmpty()) {
        r.error = similar ? QStringLiteral("No equivalent alternative exists for these values with the selected method. Try 'Automatic'.")
                          : QStringLiteral("The target cannot be reached within the game's limits (sliders 1-100). Try another method or a smaller change.");
        return r;
    }

    r.variantCount = candidates.size();
    r.variant = ((req.variant % r.variantCount) + r.variantCount) % r.variantCount;
    const Candidate &c = candidates[r.variant];

    SensitivityProfile g = req.base;
    g.dpi = c.dpi;
    g.horizontal = c.h;
    g.vertical = c.v;
    g.multiplier = c.m;
    r.achievedPercent = (sens::speedRatio(D, H, M, c.dpi, c.h, c.m) - 1.0) * 100.0;
    r.achievedPercentVertical = (sens::speedRatio(D, V, M, c.dpi, c.v, c.m) - 1.0) * 100.0;
    r.originalCm = sens::cmPer360(D, H, M);
    r.newCm = sens::cmPer360(c.dpi, c.h, c.m);
    r.dpiChanged = c.dpi != D;
    r.strategy = strategyName(c.strategy);

    // Explanation of what changed and why.
    switch (c.strategy) {
    case Strategy::MultiplierOnly:
        r.explanation = QStringLiteral("Your in-game sliders stay the same; MouseSensitivityMultiplierUnit changes from %1 to %2. "
                                       "The multiplier scales both sliders, so horizontal and vertical speed change together and your vertical ratio is kept.")
                            .arg(SensitivityProfile::formatMultiplier(M), SensitivityProfile::formatMultiplier(c.m));
        break;
    case Strategy::SlidersOnly:
        r.explanation = QStringLiteral("Your multiplier stays at %1; the in-game sliders change from %2/%3 to %4/%5. "
                                       "Sliders are whole numbers, so the change is rounded to the nearest step the game allows.")
                            .arg(SensitivityProfile::formatMultiplier(M), SensitivityProfile::formatSlider(H), SensitivityProfile::formatSlider(V),
                                 SensitivityProfile::formatSlider(c.h), SensitivityProfile::formatSlider(c.v));
        break;
    case Strategy::SlidersFineMultiplier:
        r.explanation = QStringLiteral("The sliders move to %1/%2 and the multiplier is fine-tuned to %3 so the result lands on the target instead of the nearest whole slider step.")
                            .arg(SensitivityProfile::formatSlider(c.h), SensitivityProfile::formatSlider(c.v), SensitivityProfile::formatMultiplier(c.m));
        break;
    case Strategy::AltSlider:
        r.explanation = QStringLiteral("Uses a different slider scale (%1/%2) with the multiplier recalculated to %3. "
                                       "Useful if you want to fine-tune with the in-game slider later.")
                            .arg(SensitivityProfile::formatSlider(c.h), SensitivityProfile::formatSlider(c.v), SensitivityProfile::formatMultiplier(c.m));
        break;
    case Strategy::PrecisionSlider50:
        r.explanation = QStringLiteral("Sets the horizontal slider to 50 (neutral) and moves the speed into the multiplier (%1). "
                                       "This is the precision approach Ubisoft describes: the multiplier gives much finer steps than the slider.")
                            .arg(SensitivityProfile::formatMultiplier(c.m));
        break;
    case Strategy::DpiOnly:
        r.explanation = QStringLiteral("Keeps every in-game value and changes your mouse DPI from %1 to %2 (rounded to a common mouse DPI step).")
                            .arg(D).arg(c.dpi);
        break;
    case Strategy::DpiSwap:
        r.explanation = QStringLiteral("Changes your mouse DPI from %1 to %2 and compensates with the multiplier (%3), keeping the in-game sliders.")
                            .arg(D).arg(c.dpi).arg(SensitivityProfile::formatMultiplier(c.m));
        break;
    }
    if (similar)
        r.explanation.prepend(QStringLiteral("Same turn speed expressed differently. "));

    if (r.dpiChanged)
        r.notes << QStringLiteral("DPI is a mouse hardware setting: change it in your mouse software. It also changes your Windows cursor and every other game, "
                                  "while in-game values affect only Siege.");
    if (!req.base.multiplier)
        r.notes << QStringLiteral("Your multiplier was unknown, so the default 0.020000 was assumed.");
    if (std::abs(r.achievedPercent - r.targetPercent) >= 0.05 && !similar)
        r.notes << QStringLiteral("Requested %1, achieved %2 after rounding to values the game accepts.").arg(pct(r.targetPercent), pct(r.achievedPercent));
    if (std::abs(r.achievedPercentVertical - r.achievedPercent) >= 0.5)
        r.notes << QStringLiteral("Vertical changes by %1 (rounded slider), horizontal by %2.").arg(pct(r.achievedPercentVertical), pct(r.achievedPercent));

    // ADS handling. ADS is applied on top of hipfire, so unchanged ADS sliders scale with hipfire.
    if (req.base.hasAnyAds()) {
        if (req.adsMode == AdsMode::KeepAdsSpeed && std::abs(r.achievedPercent) > 1e-9) {
            const double f = 1.0 / (1.0 + r.achievedPercent / 100.0);
            bool clamped = false;
            auto adj = [&](std::optional<double> &v, double maxV) {
                if (!v)
                    return;
                const double raw = std::round(*v * f);
                const double c2 = std::clamp(raw, 1.0, maxV);
                clamped |= c2 != raw;
                v = c2;
            };
            adj(g.adsGlobal, 200);
            for (auto &s : g.adsScopes)
                adj(s, 200);
            adj(g.legacyAds, 100);
            r.notes << QStringLiteral("ADS sliders were scaled by %1 so aiming down sights feels the same as before.").arg(f, 0, 'f', 3);
            if (clamped)
                r.notes << QStringLiteral("Some ADS values hit the slider limit and could not be fully compensated.");
        } else {
            r.notes << QStringLiteral("ADS sliders are unchanged. ADS is applied on top of hipfire, so ADS speed changes by the same %1.").arg(pct(r.achievedPercent));
        }
    }
    r.notes << QStringLiteral("Hipfire sensitivity in Siege does not depend on FOV; changing FOV changes how fast things look, not how far you turn.");

    r.generated = g;
    r.ok = true;
    return r;
}

} // namespace r6
