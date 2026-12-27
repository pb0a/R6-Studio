#include "ui/dialogs/GameFolderDialog.h"

#include "app/AppContext.h"
#include "core/file_manager/ConfigDiscovery.h"
#include "core/file_manager/GameDetector.h"
#include "ui/dialogs/Dialogs.h"

#include <QDir>
#include <QFileDialog>

namespace r6 {

bool chooseGameFolder(AppContext &ctx, QWidget *parent, const QString &title)
{
    const QString dir = QFileDialog::getExistingDirectory(parent, title);
    if (dir.isEmpty())
        return false;
    const QString native = QDir::toNativeSeparators(dir);
    if (GameDetector::isGameInstallation(dir)) {
        ctx.setManualGameDir(dir);
        ctx.notify(ToastType::Success, QStringLiteral("Game folder set"), native);
        return true;
    }
    if (ConfigDiscovery::isSettingsFolder(dir)) {
        dialogs::message(parent, QStringLiteral("That is your Siege settings folder"),
                         QStringLiteral("Choose the folder with RainbowSix.exe in it."),
                         QStringLiteral("info"));
        return false;
    }
    if (!dialogs::confirm(parent, QStringLiteral("Use this folder anyway?"),
                          QStringLiteral("There is no RainbowSix.exe in it."),
                          QStringLiteral("Use anyway")))
        return false;
    ctx.setManualGameDir(dir);
    ctx.notify(ToastType::Success, QStringLiteral("Game folder set"), native);
    return true;
}

} // namespace r6
