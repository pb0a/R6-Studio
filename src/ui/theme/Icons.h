#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace r6::icons {

/// R6 STUDIO's custom line-icon set (24x24 SVG, drawn for this app), rendered in any colour.
QPixmap pixmap(const QString &name, const QColor &color, int size, qreal dpr = 2.0);
QIcon icon(const QString &name, const QColor &color, int size = 18);
bool exists(const QString &name);

} // namespace r6::icons
