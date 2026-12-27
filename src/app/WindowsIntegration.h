#pragma once

#include <QColor>
#include <QSize>
#include <QString>

class QWidget;

namespace r6::win {

/// Dark, theme-coloured window frame (Windows 10/11 DWM attributes).
void styleWindowFrame(QWidget *window);

/// The resolution of the main screen as set in Windows, in real pixels: not changed by scaling,
/// nor by a game that is running in fullscreen with another one.
QSize desktopResolution();

/// The executable the user actually starts: the single-file "R6 STUDIO.exe" when the app was
/// started through it (it sets R6STUDIO_LAUNCHER), otherwise this executable. Shortcuts and file
/// associations point here so they survive updates of the extracted runtime.
QString launcherPath();

QString desktopShortcutPath();
QString startMenuShortcutPath();
/// Creates a .lnk pointing at the running executable, using its embedded ouroboros icon.
bool createShortcut(const QString &linkPath, QString *error);
bool shortcutExists(const QString &linkPath);

/// Per-user association of .r6preset files with R6 STUDIO (HKCU, no admin rights needed),
/// so exported presets show the R6 STUDIO icon and open in the app.
bool registerPresetFileType(QString *error);
bool unregisterPresetFileType(QString *error);
bool isPresetFileTypeRegistered();

void revealInExplorer(const QString &path);
void openFolder(const QString &path);

} // namespace r6::win
