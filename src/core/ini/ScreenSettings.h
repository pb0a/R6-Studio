#pragma once

#include "core/ini/IniDiff.h"

#include <QSize>
#include <QString>
#include <optional>

namespace r6 {

class IniDocument;

/// What decides how Siege's picture looks: field of view, resolution, window and aspect ratio.
/// All of it is in [DISPLAY_SETTINGS] and is only read when the game starts.
struct ScreenSettings
{
    enum WindowMode { Fullscreen = 0, Window = 1, Borderless = 2 };
    enum Aspect { AsScreen = 0, AsResolution = 1, FirstRatio = 2, LastRatio = 9 };

    std::optional<double> fov; ///< vertical, 60 to 90
    QSize resolution;          ///< empty = unknown or chosen by the game
    std::optional<int> windowMode;
    std::optional<int> aspect;

    static ScreenSettings fromIni(const IniDocument &doc);
    QList<IniValue> toIniValues() const;

    /// "Fullscreen", "Window", "Borderless window"; empty for a number the game does not have.
    static QString windowModeName(int mode);
    /// "Same as the screen", "4:3"...; empty for a number the game does not have.
    static QString aspectName(int aspect);
    /// "4:3" or "1.333" -> 3; nothing if the game has no such option.
    static std::optional<int> aspectFor(const QString &ratio);
    /// "1920 x 1080"
    static QString sizeText(const QSize &size);
    /// "1920x1080", "1920 x 1080 (your screen)" -> size; empty if it is not a usable resolution.
    static QSize sizeFrom(const QString &text);
    /// Width / height of the picture the game draws.
    double pictureRatio(const QSize &screen) const;
};

} // namespace r6
