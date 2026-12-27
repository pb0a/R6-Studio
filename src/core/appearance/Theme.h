#pragma once

#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <array>
#include <optional>

namespace r6 {

/// Every customisable interface colour.
/// The first 18 roles are defined by each theme; the last 6 ("derived") follow
/// other roles automatically (e.g. progress bars follow the primary accent)
/// unless the user overrides them.
enum class ColorRole {
    PrimaryAccent,
    SecondaryAccent,
    Background,
    BackgroundSecondary,
    Card,
    Navigation,
    Text,
    TextSecondary,
    Border,
    Button,
    ButtonHover,
    NavActive,
    Slider,
    Toggle,
    Input,
    Success,
    Warning,
    Error,
    // ---- derived roles
    Dropdown,
    Progress,
    Scrollbar,
    Selection,
    Hover,
    Notification,
    Count
};
inline constexpr int kColorRoleCount = static_cast<int>(ColorRole::Count);
inline constexpr int kBaseRoleCount = 18;

QString roleKey(ColorRole r);
QString roleLabel(ColorRole r);
QString roleDescription(ColorRole r);
std::optional<ColorRole> roleFromKey(const QString &key);
QList<ColorRole> allRoles();
bool isDerivedRole(ColorRole r);
/// Default for a derived role, computed from the other (effective) colours.
QColor deriveRole(ColorRole r, const std::array<QColor, kColorRoleCount> &colors);

struct ThemeDef
{
    QString id;
    QString name;
    QString description;
    std::array<QColor, kColorRoleCount> colors;
    QColor color(ColorRole r) const { return colors[static_cast<int>(r)]; }
    bool isLight() const;
};

const QList<ThemeDef> &builtinThemes();
const ThemeDef &themeById(const QString &id); ///< falls back to the default theme
QString defaultThemeId();
bool isBuiltinTheme(const QString &id);

/// A named accent colour with its light / base / deep shades (Appearance swatches).
struct AccentFamily
{
    QString name;
    QColor light;
    QColor base;
    QColor deep;
};
const QList<AccentFamily> &accentFamilies();

/// A user-saved theme: a base theme plus colour overrides.
struct CustomTheme
{
    QString id;
    QString name;
    QString base = QStringLiteral("midnight");
    QMap<QString, QString> overrides; ///< roleKey -> #RRGGBB
    QJsonObject toJson() const;
    static CustomTheme fromJson(const QJsonObject &o);
};

struct BackgroundSettings
{
    QString path;          ///< copy of the image inside the data folder
    QString originalName;  ///< file name the user imported
    double opacity = 0.55; ///< image opacity 0..1
    int blur = 0;          ///< blur radius in px 0..40
    double dim = 0.45;     ///< darkening overlay for readability 0..0.9
    QString mode = QStringLiteral("cover");     ///< cover | contain | stretch
    QString position = QStringLiteral("center"); ///< center, top, bottom, left, right, top-left, ...
    bool enabled() const { return !path.isEmpty(); }
    /// True if a change from `other` needs the image re-rendered (not just repainted).
    bool layoutDiffers(const BackgroundSettings &other) const;
    QJsonObject toJson() const;
    static BackgroundSettings fromJson(const QJsonObject &o);
};

/// Corner radius in px for something that has a radius of `roundest` at full roundness.
double cornerRadius(int roundness, double roundest);

struct AppearanceSettings
{
    static constexpr int kLookVersion = 3; ///< 2 = version 1.2 (Viper, side menu), 3 = version 1.3 (black and white, square)
    static constexpr int kDefaultRoundness = 1;
    QString themeId = defaultThemeId();
    QMap<QString, QString> overrides; ///< roleKey -> #RRGGBB
    QString customThemeId;            ///< saved custom theme currently applied ("" = none)
    QList<CustomTheme> customThemes;  ///< user data: survives "reset preferences"
    BackgroundSettings background;
    int roundness = kDefaultRoundness; ///< 1 = square corners, 100 = as round as each part can be
    double cardOpacity = 0.90; ///< card transparency when a background image is set
    bool animations = true;

    const CustomTheme *findCustom(const QString &id) const;
    QJsonObject toJson() const;
    static AppearanceSettings fromJson(const QJsonObject &o);
};

/// Effective colours: base theme + user overrides (+ derived roles).
struct Palette
{
    std::array<QColor, kColorRoleCount> colors;
    QColor operator[](ColorRole r) const { return colors[static_cast<int>(r)]; }
    static Palette from(const AppearanceSettings &s);
    static Palette from(const QString &themeId, const QMap<QString, QString> &overrides);
    /// Readable text colour on top of `bg`.
    static QColor onColor(const QColor &bg);
    bool isLight() const;
};

} // namespace r6
