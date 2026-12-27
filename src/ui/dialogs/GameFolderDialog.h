#pragma once

#include <QString>

class QWidget;

namespace r6 {

class AppContext;

/// Lets the user pick the Rainbow Six Siege *installation* folder ("Locate game", Settings).
///
/// The settings folder (Documents\My Games\Rainbow Six - Siege) is refused with an explanation:
/// registering it as the game folder would make R6 STUDIO treat the user's own GameSettings.ini
/// files as protected game files. A folder without the game executable or data asks for
/// confirmation first. Returns true if the game folder was changed.
bool chooseGameFolder(AppContext &ctx, QWidget *parent, const QString &title);

} // namespace r6
