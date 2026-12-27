#pragma once

#include <QList>
#include <QString>
#include <array>
#include <optional>

namespace r6 {

/// Setting categories used to organise INI entries in the editor and apply dialogs.
/// System = values that describe this particular PC (file version, GPU identity, hardware info,
/// read-only data). They are never applied to other files unless the user explicitly includes them.
enum class Category { Graphics, Display, Resolution, Performance, Audio, Controls, Mouse, Interface, System, Other };

QString categoryName(Category c);
QList<Category> allCategories();
std::optional<Category> categoryFromName(const QString &name);

enum class ValueKind { Integer, Decimal, Boolean, Text };

/// A GameSettings.ini key whose meaning is backed by a cited source.
///
/// R6 STUDIO only describes, validates and offers "reset" for keys in this
/// list. Every other key in a real file is still shown and preserved, but is
/// labelled as not verified.
struct KeySpec
{
    QString section;
    QString key;
    QString label;
    QString description;
    Category category = Category::Other;
    ValueKind kind = ValueKind::Text;
    double minValue = 0;
    double maxValue = 0;      ///< 0 = no upper bound known
    QString defaultValue;     ///< empty = no documented default
    QString source;
};

/// One scope of the current game and the INI key that stores its slider.
///
/// The keys are older than the scopes: what the game's menu calls 3.5x is stored under
/// "ADSMouseSensitivity4x". 8.0x replaced 12.0x in Y11S3 (Ubisoft, Y11S3 designer's notes).
struct ScopeDef
{
    const char *id;     ///< "1x", "2.5x", ... (used in JSON)
    const char *label;  ///< "1.0x"
    const char *iniKey; ///< "ADSMouseSensitivity1x"
    double fovFactor;   ///< field of view through the scope / hipfire field of view (vertical)
};

inline constexpr int kScopeCount = 5;
const std::array<ScopeDef, kScopeCount> &scopes();
/// The scope for an id, label or INI key, -1 if there is none. Names from older versions of the game or
/// of R6 Studio ("4x" for 3.5x, "12x" for 8.0x) are found too and set `older`: a value under
/// the scope's own name goes before them.
int scopeIndexForId(const QString &id, bool *older = nullptr);
/// A slider for a scope Siege no longer has (1.5x, 2.0x, 3.0x, 12.0x). It stays in the file but is not shown.
bool isOldScopeKey(const QString &key);

namespace keys {
inline const QString Input = QStringLiteral("INPUT");
inline const QString Yaw = QStringLiteral("MouseYawSensitivity");
inline const QString Pitch = QStringLiteral("MousePitchSensitivity");
inline const QString Multiplier = QStringLiteral("MouseSensitivityMultiplierUnit");
inline const QString XFactorAiming = QStringLiteral("XFactorAiming");
inline const QString LegacyAds = QStringLiteral("AimDownSightsMouse");
inline const QString AdsUseSpecific = QStringLiteral("ADSMouseUseSpecific");
inline const QString AdsGlobal = QStringLiteral("ADSMouseSensitivityGlobal");
inline const QString AdsMultiplier = QStringLiteral("ADSMouseMultiplierUnit");
inline const QString Overall = QStringLiteral("MouseSensitivity");   ///< present in Version=2 (Siege X era) files
inline const QString DisplaySettings = QStringLiteral("DISPLAY_SETTINGS");
inline const QString Fov = QStringLiteral("DefaultFOV");
inline const QString ResolutionWidth = QStringLiteral("ResolutionWidth");
inline const QString ResolutionHeight = QStringLiteral("ResolutionHeight");
inline const QString WindowMode = QStringLiteral("WindowMode");
inline const QString AspectRatio = QStringLiteral("AspectRatio");
} // namespace keys

const QList<KeySpec> &verifiedKeys();
const KeySpec *findVerifiedKey(const QString &key);

/// Plain name for a setting: "1.0x scope", "Mouse multiplier"; other keys are split into words
/// ("AspectRatio" -> "Aspect ratio").
QString readableKey(const QString &key);
/// A value without the game's padding: "84.000000" -> "84", yes/no settings as On / Off.
QString readableValue(const QString &key, const QString &value);

/// Groups any key (verified or not) into a category using its verified spec,
/// or otherwise the section and key names found in the actual file.
Category categorize(const QString &section, const QString &key);

} // namespace r6
