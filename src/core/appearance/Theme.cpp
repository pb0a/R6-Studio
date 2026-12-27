#include "core/appearance/Theme.h"

#include <QJsonArray>
#include <QUuid>
#include <algorithm>

namespace r6 {

namespace {

QColor mixColor(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(float(a.redF() * (1 - t) + b.redF() * t), float(a.greenF() * (1 - t) + b.greenF() * t),
                            float(a.blueF() * (1 - t) + b.blueF() * t));
}

double luminance(const QColor &c) { return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF(); }

} // namespace

QList<ColorRole> allRoles()
{
    QList<ColorRole> l;
    for (int i = 0; i < kColorRoleCount; ++i)
        l << static_cast<ColorRole>(i);
    return l;
}

bool isDerivedRole(ColorRole r) { return static_cast<int>(r) >= kBaseRoleCount; }

QColor deriveRole(ColorRole r, const std::array<QColor, kColorRoleCount> &c)
{
    auto get = [&](ColorRole x) { return c[static_cast<int>(x)]; };
    switch (r) {
    case ColorRole::Dropdown: return get(ColorRole::Card);
    case ColorRole::Progress: return get(ColorRole::PrimaryAccent);
    case ColorRole::Scrollbar: return get(ColorRole::TextSecondary);
    case ColorRole::Selection: return get(ColorRole::PrimaryAccent);
    case ColorRole::Hover: return get(ColorRole::ButtonHover);
    case ColorRole::Notification: return mixColor(get(ColorRole::Card), get(ColorRole::ButtonHover), 0.35);
    default: return get(r);
    }
}

QString roleKey(ColorRole r)
{
    switch (r) {
    case ColorRole::PrimaryAccent: return QStringLiteral("primaryAccent");
    case ColorRole::SecondaryAccent: return QStringLiteral("secondaryAccent");
    case ColorRole::Background: return QStringLiteral("background");
    case ColorRole::BackgroundSecondary: return QStringLiteral("backgroundSecondary");
    case ColorRole::Card: return QStringLiteral("card");
    case ColorRole::Navigation: return QStringLiteral("navigation");
    case ColorRole::Text: return QStringLiteral("text");
    case ColorRole::TextSecondary: return QStringLiteral("textSecondary");
    case ColorRole::Border: return QStringLiteral("border");
    case ColorRole::Button: return QStringLiteral("button");
    case ColorRole::ButtonHover: return QStringLiteral("buttonHover");
    case ColorRole::NavActive: return QStringLiteral("navActive");
    case ColorRole::Slider: return QStringLiteral("slider");
    case ColorRole::Toggle: return QStringLiteral("toggle");
    case ColorRole::Input: return QStringLiteral("input");
    case ColorRole::Success: return QStringLiteral("success");
    case ColorRole::Warning: return QStringLiteral("warning");
    case ColorRole::Error: return QStringLiteral("error");
    case ColorRole::Dropdown: return QStringLiteral("dropdown");
    case ColorRole::Progress: return QStringLiteral("progress");
    case ColorRole::Scrollbar: return QStringLiteral("scrollbar");
    case ColorRole::Selection: return QStringLiteral("selection");
    case ColorRole::Hover: return QStringLiteral("hover");
    case ColorRole::Notification: return QStringLiteral("notification");
    case ColorRole::Count: break;
    }
    return {};
}

QString roleLabel(ColorRole r)
{
    switch (r) {
    case ColorRole::PrimaryAccent: return QStringLiteral("Highlight");
    case ColorRole::SecondaryAccent: return QStringLiteral("Second highlight");
    case ColorRole::Background: return QStringLiteral("Background");
    case ColorRole::BackgroundSecondary: return QStringLiteral("Second background");
    case ColorRole::Card: return QStringLiteral("Panels");
    case ColorRole::Navigation: return QStringLiteral("Tabs");
    case ColorRole::Text: return QStringLiteral("Text");
    case ColorRole::TextSecondary: return QStringLiteral("Quiet text");
    case ColorRole::Border: return QStringLiteral("Lines and borders");
    case ColorRole::Button: return QStringLiteral("Buttons");
    case ColorRole::ButtonHover: return QStringLiteral("Buttons you point at");
    case ColorRole::NavActive: return QStringLiteral("Current tab");
    case ColorRole::Slider: return QStringLiteral("Sliders");
    case ColorRole::Toggle: return QStringLiteral("Switches and ticks");
    case ColorRole::Input: return QStringLiteral("Text boxes");
    case ColorRole::Success: return QStringLiteral("Success");
    case ColorRole::Warning: return QStringLiteral("Warning");
    case ColorRole::Error: return QStringLiteral("Error");
    case ColorRole::Dropdown: return QStringLiteral("Lists and menus");
    case ColorRole::Progress: return QStringLiteral("Progress bars");
    case ColorRole::Scrollbar: return QStringLiteral("Scroll bars");
    case ColorRole::Selection: return QStringLiteral("Selected items");
    case ColorRole::Hover: return QStringLiteral("Rows you point at");
    case ColorRole::Notification: return QStringLiteral("Messages");
    case ColorRole::Count: break;
    }
    return {};
}

QString roleDescription(ColorRole r)
{
    switch (r) {
    case ColorRole::PrimaryAccent: return QStringLiteral("The main buttons and whatever is selected.");
    case ColorRole::SecondaryAccent: return QStringLiteral("Used next to the highlight in a few places.");
    case ColorRole::Background: return QStringLiteral("Behind everything.");
    case ColorRole::BackgroundSecondary: return QStringLiteral("Behind windows that open on top.");
    case ColorRole::Card: return QStringLiteral("Boxes that stand out from the background.");
    case ColorRole::Navigation: return QStringLiteral("The bar with the tabs at the bottom.");
    case ColorRole::Text: return QStringLiteral("Most of the words.");
    case ColorRole::TextSecondary: return QStringLiteral("Explanations and less important words.");
    case ColorRole::Border: return QStringLiteral("Lines between rows, and input borders.");
    case ColorRole::Button: return QStringLiteral("Ordinary buttons.");
    case ColorRole::ButtonHover: return QStringLiteral("Ordinary buttons while the mouse is on them.");
    case ColorRole::NavActive: return QStringLiteral("Icon and line of the tab you are on.");
    case ColorRole::Slider: return QStringLiteral("Filled part of sliders.");
    case ColorRole::Toggle: return QStringLiteral("Switches that are on, and ticks.");
    case ColorRole::Input: return QStringLiteral("Boxes you type in.");
    case ColorRole::Success: return QStringLiteral("When something worked.");
    case ColorRole::Warning: return QStringLiteral("When something needs attention.");
    case ColorRole::Error: return QStringLiteral("When something failed, and buttons that delete.");
    case ColorRole::Dropdown: return QStringLiteral("Lists that open. Follows the panels until you change it.");
    case ColorRole::Progress: return QStringLiteral("Follows the highlight until you change it.");
    case ColorRole::Scrollbar: return QStringLiteral("Follows the quiet text until you change it.");
    case ColorRole::Selection: return QStringLiteral("Selected rows and text.");
    case ColorRole::Hover: return QStringLiteral("Rows and menu items while the mouse is on them.");
    case ColorRole::Notification: return QStringLiteral("The messages in the corner.");
    case ColorRole::Count: break;
    }
    return {};
}

std::optional<ColorRole> roleFromKey(const QString &key)
{
    for (ColorRole r : allRoles())
        if (roleKey(r) == key)
            return r;
    return std::nullopt;
}

namespace {

ThemeDef make(const char *id, const char *name, const char *desc, std::initializer_list<const char *> hex)
{
    ThemeDef t;
    t.id = QLatin1String(id);
    t.name = QLatin1String(name);
    t.description = QLatin1String(desc);
    int i = 0;
    for (const char *h : hex)
        t.colors[i++] = QColor(QLatin1String(h));
    for (int r = kBaseRoleCount; r < kColorRoleCount; ++r)
        t.colors[r] = deriveRole(static_cast<ColorRole>(r), t.colors);
    return t;
}

} // namespace

bool ThemeDef::isLight() const { return luminance(color(ColorRole::Background)) > 0.5; }

const QList<ThemeDef> &builtinThemes()
{
    // Order: primary, secondary, bg, bg2, card, nav, text, text2, border, button, buttonHover,
    //        navActive, slider, toggle, input, success, warning, error
    static const QList<ThemeDef> themes = {
        make("black_white", "Black and white", "Pure black with white.",
             {"#FFFFFF", "#C4C4C4", "#000000", "#0A0A0A", "#0E0E0E", "#000000", "#FFFFFF", "#A6A6A6", "#303030",
              "#1C1C1C", "#2B2B2B", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#0A0A0A", "#8FD6A4", "#EBCB7A", "#FF8F85"}),
        make("viper", "Viper", "Dark green with amber.",
             {"#F0B13A", "#F6CB78", "#16211E", "#1A2622", "#1E2C28", "#111A17", "#EDE9DA", "#A9B8B2", "#3A4D47",
              "#273833", "#33473F", "#F0B13A", "#F0B13A", "#F0B13A", "#131D1A", "#8FCF9B", "#F0B13A", "#F2917E"}),
        make("midnight", "Midnight", "Near black with quiet blue.",
             {"#3B82F6", "#60A5FA", "#07090D", "#0C1016", "#111620", "#0A0D13", "#E8EDF5", "#8A94A6", "#1E2633",
              "#161E2B", "#1F2A3D", "#4F8EF7", "#3B82F6", "#3B82F6", "#0D121A", "#22C55E", "#F59E0B", "#EF4444"}),
        make("luxury", "Luxury", "Black with gold.",
             {"#D4AF37", "#F1D78A", "#070605", "#0D0B08", "#14110C", "#0B0906", "#F3EBDD", "#A39782", "#2B2418",
              "#1C1810", "#2A2315", "#E2BF4F", "#D4AF37", "#D4AF37", "#0F0D09", "#6BCB77", "#E9B949", "#E5484D"}),
        make("crimson", "Crimson", "Black with bold red.",
             {"#E11D48", "#FB7185", "#080505", "#0E0909", "#160D0F", "#0B0707", "#F3E9E9", "#A08B8C", "#2C1A1D",
              "#1F1215", "#2C171B", "#F43F5E", "#E11D48", "#E11D48", "#110A0B", "#22C55E", "#F59E0B", "#FF6B6B"}),
        make("arctic", "Arctic", "Dark grey with icy blue.",
             {"#7DD3FC", "#BAE6FD", "#0B0E12", "#11161C", "#161D25", "#0E1318", "#EAF4FA", "#8FA3B3", "#243140",
              "#1B2430", "#243142", "#93DDFD", "#7DD3FC", "#38BDF8", "#10161D", "#34D399", "#FBBF24", "#F87171"}),
        make("emerald", "Emerald", "Black with rich green.",
             {"#10B981", "#6EE7B7", "#050806", "#09100C", "#0E1712", "#07100B", "#E6F4EC", "#87A394", "#1B2C22",
              "#12211A", "#192D23", "#34D399", "#10B981", "#10B981", "#0A130E", "#34D399", "#FBBF24", "#F87171"}),
        make("purple_haze", "Purple Haze", "Dark purple with violet.",
             {"#A855F7", "#C084FC", "#0B0712", "#110B1C", "#170F26", "#0E0918", "#EFE8FB", "#9C8FB8", "#2B1F44",
              "#1E1433", "#291B46", "#B974FA", "#A855F7", "#A855F7", "#120C1F", "#4ADE80", "#FBBF24", "#F87171"}),
        make("minimal", "Minimal", "Dark grey, no colour.",
             {"#D4D4D8", "#A1A1AA", "#0E0E0F", "#141416", "#1A1A1D", "#121214", "#EDEDED", "#8E8E93", "#2A2A2E",
              "#232326", "#2D2D31", "#F4F4F5", "#A1A1AA", "#D4D4D8", "#151517", "#4ADE80", "#FACC15", "#F87171"}),
        make("ocean", "Ocean", "Sea black with teal.",
             {"#14B8A6", "#5EEAD4", "#05090B", "#0A1114", "#0E171B", "#08100F", "#E6F5F3", "#86A3A0", "#1A2C2F",
              "#112024", "#183036", "#2DD4BF", "#14B8A6", "#14B8A6", "#0B1417", "#34D399", "#FBBF24", "#F87171"}),
        make("sunset", "Sunset", "Warm charcoal with orange.",
             {"#F97316", "#FDBA74", "#0B0705", "#120C08", "#18100B", "#0E0906", "#F7EDE6", "#A8907F", "#2E2017",
              "#21160F", "#2E1F15", "#FB923C", "#F97316", "#F97316", "#130D09", "#4ADE80", "#FACC15", "#F87171"}),
        make("rose", "Rose", "Dark plum with soft pink.",
             {"#EC4899", "#F9A8D4", "#0B0609", "#120A0F", "#190E15", "#0E080C", "#F8E9F1", "#A88B9A", "#2E1A26",
              "#22121B", "#301A27", "#F472B6", "#EC4899", "#EC4899", "#130B10", "#4ADE80", "#FBBF24", "#FB7185"}),
        make("cyber", "Cyber", "Neon magenta with cyan.",
             {"#D946EF", "#22D3EE", "#07060D", "#0D0B17", "#13101F", "#0A0812", "#F0E9FF", "#9A90B8", "#27203F",
              "#1A1530", "#241D42", "#22D3EE", "#D946EF", "#22D3EE", "#0E0B19", "#4ADE80", "#FACC15", "#FB7185"}),
        make("forest", "Forest", "Dark forest with lime.",
             {"#84CC16", "#D9F99D", "#060805", "#0B0F09", "#10160D", "#090C07", "#EEF5E6", "#93A486", "#1F2A18",
              "#162013", "#1F2D1A", "#A3E635", "#84CC16", "#84CC16", "#0C110A", "#4ADE80", "#FACC15", "#F87171"}),
        make("royal", "Royal", "Navy with royal blue.",
             {"#4169E1", "#D4AF37", "#05060C", "#0A0C16", "#0F121F", "#080A12", "#ECEFFB", "#8E95B5", "#1D2340",
              "#141A33", "#1C2445", "#6C8CFF", "#4169E1", "#4169E1", "#0B0E1A", "#4ADE80", "#E9B949", "#F87171"}),
        make("lavender", "Lavender", "Dark violet with lavender.",
             {"#B8A9F0", "#E2D9FF", "#09080D", "#0F0D16", "#15121F", "#0C0A12", "#F1EEFB", "#9D97B5", "#26213A",
              "#1A162B", "#241F3B", "#C9BDF7", "#B8A9F0", "#B8A9F0", "#100E18", "#4ADE80", "#FBBF24", "#F87171"}),
        make("mint", "Mint", "Dark slate with mint.",
             {"#98E8C1", "#C6F6E4", "#070A09", "#0C1210", "#111916", "#0A0F0D", "#EAF7F1", "#8AA79A", "#1C2C26",
              "#14201C", "#1C2C27", "#A7F0CD", "#98E8C1", "#98E8C1", "#0D1412", "#4ADE80", "#FBBF24", "#F87171"}),
        make("amber_night", "Amber Night", "Smoky black with amber.",
             {"#F59E0B", "#FCD34D", "#080604", "#0F0B07", "#15100A", "#0B0805", "#F7F0E4", "#A8977B", "#2B2214",
              "#1F180E", "#2B2113", "#FBBF24", "#F59E0B", "#F59E0B", "#110D08", "#4ADE80", "#FACC15", "#F87171"}),
        make("navy", "Navy", "Deep navy with sky blue.",
             {"#38BDF8", "#7DD3FC", "#050A18", "#0A1226", "#0E1830", "#08102A", "#E8EEFF", "#8D9CC0", "#1C2A4D",
              "#132045", "#1A2B5C", "#38BDF8", "#38BDF8", "#38BDF8", "#0A1430", "#34D399", "#FBBF24", "#F87171"}),
        make("daylight", "Daylight", "Light, with blue.",
             {"#2563EB", "#60A5FA", "#F4F6FA", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#101828", "#5B6476", "#DDE2EA",
              "#EEF1F6", "#E3E8F0", "#2563EB", "#2563EB", "#2563EB", "#F8FAFC", "#16A34A", "#D97706", "#DC2626"}),
    };
    return themes;
}

QString defaultThemeId() { return builtinThemes().first().id; }

const ThemeDef &themeById(const QString &id)
{
    for (const ThemeDef &t : builtinThemes())
        if (t.id == id)
            return t;
    return builtinThemes().first();
}

bool isBuiltinTheme(const QString &id)
{
    for (const ThemeDef &t : builtinThemes())
        if (t.id == id)
            return true;
    return false;
}

const QList<AccentFamily> &accentFamilies()
{
    static const QList<AccentFamily> families = [] {
        const QList<std::array<const char *, 4>> raw = {
            {"Teal", "#5EEAD4", "#14B8A6", "#0F766E"},       {"Turquoise", "#6EE7E0", "#30D5C8", "#1A9E95"},
            {"Cyan", "#67E8F9", "#06B6D4", "#0E7490"},       {"Sky Blue", "#7DD3FC", "#38BDF8", "#0284C7"},
            {"Royal Blue", "#93A5FF", "#4169E1", "#2B4BC2"}, {"Navy", "#6D8BD8", "#2C4A9A", "#1E3A8A"},
            {"Purple", "#C4A1FF", "#9333EA", "#6B21A8"},     {"Violet", "#C4B5FD", "#8B5CF6", "#6D28D9"},
            {"Lavender", "#E2D9FF", "#B8A9F0", "#8E7CD6"},   {"Pink", "#F9A8D4", "#EC4899", "#BE185D"},
            {"Hot Pink", "#FF8AC9", "#FF2E9A", "#D10F72"},   {"Rose", "#FDA4AF", "#F43F5E", "#BE123C"},
            {"Magenta", "#F0A6FF", "#D946EF", "#A21CAF"},    {"Crimson", "#F87193", "#DC143C", "#A50E2D"},
            {"Red", "#FCA5A5", "#EF4444", "#B91C1C"},        {"Orange", "#FDBA74", "#F97316", "#C2410C"},
            {"Amber", "#FCD34D", "#F59E0B", "#B45309"},      {"Gold", "#F3DE8A", "#D4AF37", "#A8862A"},
            {"Yellow", "#FDE68A", "#FACC15", "#CA8A04"},     {"Lime", "#D9F99D", "#84CC16", "#4D7C0F"},
            {"Green", "#86EFAC", "#22C55E", "#15803D"},      {"Emerald", "#6EE7B7", "#10B981", "#047857"},
            {"Mint", "#D1FAE5", "#98E8C1", "#5FCF9F"},       {"White", "#FFFFFF", "#F4F4F5", "#E4E4E7"},
            {"Silver", "#E5E7EB", "#C0C0C0", "#9CA3AF"},     {"Gray", "#D1D5DB", "#9CA3AF", "#6B7280"},
        };
        QList<AccentFamily> out;
        for (const auto &r : raw)
            out.append({QString::fromLatin1(r[0]), QColor(QLatin1String(r[1])), QColor(QLatin1String(r[2])), QColor(QLatin1String(r[3]))});
        return out;
    }();
    return families;
}

// ------------------------------------------------------------------ custom themes

QJsonObject CustomTheme::toJson() const
{
    QJsonObject ov;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        ov.insert(it.key(), it.value());
    return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("name"), name}, {QStringLiteral("base"), base}, {QStringLiteral("overrides"), ov}};
}

CustomTheme CustomTheme::fromJson(const QJsonObject &o)
{
    CustomTheme t;
    t.id = o.value(QStringLiteral("id")).toString();
    if (t.id.isEmpty())
        t.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    t.name = o.value(QStringLiteral("name")).toString(QStringLiteral("Custom theme")).trimmed();
    t.base = themeById(o.value(QStringLiteral("base")).toString(QStringLiteral("midnight"))).id;
    const QJsonObject ov = o.value(QStringLiteral("overrides")).toObject();
    for (auto it = ov.begin(); it != ov.end(); ++it)
        if (roleFromKey(it.key()) && QColor::isValidColorName(it.value().toString()))
            t.overrides.insert(it.key(), it.value().toString());
    return t;
}

// ------------------------------------------------------------------ background

bool BackgroundSettings::layoutDiffers(const BackgroundSettings &o) const
{
    return path != o.path || blur != o.blur || mode != o.mode || position != o.position;
}

QJsonObject BackgroundSettings::toJson() const
{
    return QJsonObject{{QStringLiteral("path"), path},
                       {QStringLiteral("originalName"), originalName},
                       {QStringLiteral("opacity"), opacity},
                       {QStringLiteral("blur"), blur},
                       {QStringLiteral("dim"), dim},
                       {QStringLiteral("mode"), mode},
                       {QStringLiteral("position"), position}};
}

BackgroundSettings BackgroundSettings::fromJson(const QJsonObject &o)
{
    BackgroundSettings b;
    b.path = o.value(QStringLiteral("path")).toString();
    b.originalName = o.value(QStringLiteral("originalName")).toString();
    b.opacity = std::clamp(o.value(QStringLiteral("opacity")).toDouble(0.55), 0.0, 1.0);
    b.blur = std::clamp(o.value(QStringLiteral("blur")).toInt(0), 0, 40);
    b.dim = std::clamp(o.value(QStringLiteral("dim")).toDouble(0.45), 0.0, 0.9);
    b.mode = o.value(QStringLiteral("mode")).toString(QStringLiteral("cover"));
    if (b.mode != QLatin1String("cover") && b.mode != QLatin1String("contain") && b.mode != QLatin1String("stretch"))
        b.mode = QStringLiteral("cover");
    b.position = o.value(QStringLiteral("position")).toString(QStringLiteral("center"));
    return b;
}

// ------------------------------------------------------------------ appearance

const CustomTheme *AppearanceSettings::findCustom(const QString &id) const
{
    for (const CustomTheme &t : customThemes)
        if (t.id == id)
            return &t;
    return nullptr;
}

double cornerRadius(int roundness, double roundest) { return roundest * (std::clamp(roundness, 1, 100) - 1) / 99.0; }

QJsonObject AppearanceSettings::toJson() const
{
    QJsonObject ov;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        ov.insert(it.key(), it.value());
    QJsonArray customs;
    for (const CustomTheme &t : customThemes)
        customs.append(t.toJson());
    return QJsonObject{{QStringLiteral("look"), kLookVersion},
                       {QStringLiteral("theme"), themeId},
                       {QStringLiteral("overrides"), ov},
                       {QStringLiteral("customThemeId"), customThemeId},
                       {QStringLiteral("customThemes"), customs},
                       {QStringLiteral("background"), background.toJson()},
                       {QStringLiteral("roundness"), roundness},
                       {QStringLiteral("cardOpacity"), cardOpacity},
                       {QStringLiteral("animations"), animations}};
}

AppearanceSettings AppearanceSettings::fromJson(const QJsonObject &o)
{
    AppearanceSettings s;
    s.themeId = themeById(o.value(QStringLiteral("theme")).toString(defaultThemeId())).id;
    const QJsonObject ov = o.value(QStringLiteral("overrides")).toObject();
    for (auto it = ov.begin(); it != ov.end(); ++it) {
        if (roleFromKey(it.key()) && QColor::isValidColorName(it.value().toString()))
            s.overrides.insert(it.key(), it.value().toString());
    }
    for (const QJsonValue &v : o.value(QStringLiteral("customThemes")).toArray())
        s.customThemes.append(CustomTheme::fromJson(v.toObject()));
    s.customThemeId = o.value(QStringLiteral("customThemeId")).toString();
    if (!s.findCustom(s.customThemeId))
        s.customThemeId.clear();
    s.background = BackgroundSettings::fromJson(o.value(QStringLiteral("background")).toObject());
    s.cardOpacity = std::clamp(o.value(QStringLiteral("cardOpacity")).toDouble(0.90), 0.4, 1.0);
    s.animations = o.value(QStringLiteral("animations")).toBool(true);
    // Older settings held the corner radius in pixels (0 to 28).
    const int oldRadius = o.value(QStringLiteral("radius")).toInt(-1);
    const int fromOld = oldRadius < 0 ? kDefaultRoundness : 1 + qRound(std::min(oldRadius, 28) * 99 / 28.0);
    s.roundness = std::clamp(o.value(QStringLiteral("roundness")).toInt(fromOld), 1, 100);
    // Settings saved with an older look: whoever never changed that look's default theme or
    // corners moves to the new ones, once. A chosen theme or own colours are left alone.
    const int look = o.isEmpty() ? kLookVersion : o.value(QStringLiteral("look")).toInt(1);
    if (look < kLookVersion) {
        const bool first = look < 2;
        if (s.themeId == QLatin1String(first ? "midnight" : "viper") && s.overrides.isEmpty() && s.customThemeId.isEmpty())
            s.themeId = defaultThemeId();
        if (oldRadius == (first ? 14 : 8))
            s.roundness = kDefaultRoundness;
    }
    return s;
}

// ------------------------------------------------------------------ palette

Palette Palette::from(const QString &themeId, const QMap<QString, QString> &overrides)
{
    Palette p;
    p.colors = themeById(themeId).colors;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        if (const auto role = roleFromKey(it.key()); role && !isDerivedRole(*role))
            p.colors[static_cast<int>(*role)] = QColor(it.value());
    // Derived roles follow the effective base colours unless explicitly overridden.
    for (int r = kBaseRoleCount; r < kColorRoleCount; ++r) {
        const auto role = static_cast<ColorRole>(r);
        const QString key = roleKey(role);
        p.colors[r] = overrides.contains(key) ? QColor(overrides.value(key)) : deriveRole(role, p.colors);
    }
    return p;
}

Palette Palette::from(const AppearanceSettings &s) { return from(s.themeId, s.overrides); }

QColor Palette::onColor(const QColor &bg) { return luminance(bg) > 0.55 ? QColor(QStringLiteral("#0A0A0C")) : QColor(QStringLiteral("#FFFFFF")); }

bool Palette::isLight() const { return luminance((*this)[ColorRole::Background]) > 0.5; }

} // namespace r6
