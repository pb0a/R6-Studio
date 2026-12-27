#pragma once

#include "core/appearance/Theme.h"

#include <QColor>
#include <QString>

namespace r6 {

struct StyleOptions
{
    int roundness = AppearanceSettings::kDefaultRoundness;
    bool hasBackground = false; ///< a background image is shown behind the UI
    double cardOpacity = 0.90;  ///< used when hasBackground
    QString iconDir;            ///< folder holding theme-coloured chevron/check SVGs
};

namespace color {
QString css(const QColor &c);
QColor mix(const QColor &a, const QColor &b, double t);
QColor withAlpha(QColor c, double alpha);
QColor lighter(const QColor &c, double amount); ///< mix towards white
} // namespace color

/// Builds the application-wide Qt style sheet from a palette. Every widget in
/// R6 STUDIO is styled from these roles, so a theme or colour change restyles everything.
QString buildStyleSheet(const Palette &p, const StyleOptions &o);

/// SVG sources for the small glyphs the style sheet references (coloured per theme).
QString chevronSvg(bool up, const QColor &c);
QString checkSvg(const QColor &c);

} // namespace r6
