#include "app/WindowsIntegration.h"

#include "ui/theme/ThemeManager.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace r6::win {

void styleWindowFrame(QWidget *window)
{
#ifdef Q_OS_WIN
    if (!window || !window->isWindow())
        return;
    auto *tm = ThemeManager::instance();
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    BOOL dark = (tm && tm->palette().isLight()) ? FALSE : TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    if (tm) {
        auto toRef = [](const QColor &c) { return COLORREF(RGB(c.red(), c.green(), c.blue())); };
        COLORREF caption = toRef(tm->color(ColorRole::Background));
        COLORREF text = toRef(tm->color(ColorRole::Text));
        COLORREF border = toRef(tm->color(ColorRole::Border));
        // Windows 11 only; silently ignored on Windows 10.
        DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
        DwmSetWindowAttribute(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof(text));
        DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof(border));
        // The window itself follows the roundness setting as far as Windows lets it.
        const DWORD shape = tm->roundness() < 20 ? 1 /*DWMWCP_DONOTROUND*/ : 0 /*DWMWCP_DEFAULT*/;
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &shape, sizeof(shape));
    }
#else
    Q_UNUSED(window)
#endif
}

QSize desktopResolution()
{
#ifdef Q_OS_WIN
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &mode) && mode.dmPelsWidth > 0 && mode.dmPelsHeight > 0)
        return QSize(int(mode.dmPelsWidth), int(mode.dmPelsHeight));
#endif
    const QScreen *s = QGuiApplication::primaryScreen();
    return s ? (QSizeF(s->size()) * s->devicePixelRatio()).toSize() : QSize();
}

QString desktopShortcutPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + QStringLiteral("/R6 STUDIO.lnk");
}

QString startMenuShortcutPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation) + QStringLiteral("/R6 STUDIO.lnk");
}

QString launcherPath()
{
    const QString launcher = qEnvironmentVariable("R6STUDIO_LAUNCHER");
    if (!launcher.isEmpty() && QFileInfo(launcher).isFile())
        return QFileInfo(launcher).absoluteFilePath();
    return QCoreApplication::applicationFilePath();
}

bool shortcutExists(const QString &linkPath) { return QFileInfo::exists(linkPath); }

bool createShortcut(const QString &linkPath, QString *error)
{
#ifdef Q_OS_WIN
    const QString exe = QDir::toNativeSeparators(launcherPath());
    const QString workDir = QDir::toNativeSeparators(QFileInfo(launcherPath()).absolutePath());
    QDir().mkpath(QFileInfo(linkPath).absolutePath());
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link));
    bool ok = false;
    if (SUCCEEDED(hr)) {
        link->SetPath(reinterpret_cast<LPCWSTR>(exe.utf16()));
        link->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(workDir.utf16()));
        link->SetIconLocation(reinterpret_cast<LPCWSTR>(exe.utf16()), 0);
        link->SetDescription(L"R6 STUDIO - Rainbow Six Siege configuration & sensitivity utility");
        IPersistFile *file = nullptr;
        hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file));
        if (SUCCEEDED(hr)) {
            const QString native = QDir::toNativeSeparators(linkPath);
            hr = file->Save(reinterpret_cast<LPCWSTR>(native.utf16()), TRUE);
            ok = SUCCEEDED(hr);
            file->Release();
        }
        link->Release();
    }
    if (SUCCEEDED(init))
        CoUninitialize();
    if (!ok && error)
        *error = QStringLiteral("Windows could not create the shortcut (0x%1).").arg(quint32(hr), 8, 16, QLatin1Char('0'));
    return ok;
#else
    if (error) *error = QStringLiteral("Shortcuts are only supported on Windows.");
    return false;
#endif
}

namespace {
const QString kClasses = QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes");
const QString kProgId = QStringLiteral("R6Studio.Preset");
} // namespace

bool registerPresetFileType(QString *error)
{
#ifdef Q_OS_WIN
    const QString exe = QDir::toNativeSeparators(launcherPath());
    QSettings ext(kClasses + QStringLiteral("\\.r6preset"), QSettings::NativeFormat);
    ext.setValue(QStringLiteral("Default"), kProgId);
    ext.setValue(QStringLiteral("Content Type"), QStringLiteral("application/json"));
    QSettings prog(kClasses + QLatin1Char('\\') + kProgId, QSettings::NativeFormat);
    prog.setValue(QStringLiteral("Default"), QStringLiteral("R6 STUDIO Preset"));
    prog.setValue(QStringLiteral("DefaultIcon/Default"), QStringLiteral("\"%1\",0").arg(exe));
    prog.setValue(QStringLiteral("shell/open/command/Default"), QStringLiteral("\"%1\" \"%2\"").arg(exe, QStringLiteral("%1")));
    ext.sync();
    prog.sync();
    if (ext.status() != QSettings::NoError || prog.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("Could not write the file association to the registry.");
        return false;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (error) *error = QStringLiteral("Only supported on Windows.");
    return false;
#endif
}

bool unregisterPresetFileType(QString *error)
{
#ifdef Q_OS_WIN
    QSettings classes(kClasses, QSettings::NativeFormat);
    classes.remove(QStringLiteral(".r6preset"));
    classes.remove(kProgId);
    classes.sync();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (classes.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("Could not remove the association.");
        return false;
    }
    return true;
#else
    Q_UNUSED(error)
    return false;
#endif
}

bool isPresetFileTypeRegistered()
{
#ifdef Q_OS_WIN
    QSettings ext(kClasses + QStringLiteral("\\.r6preset"), QSettings::NativeFormat);
    return ext.value(QStringLiteral("Default")).toString() == kProgId;
#else
    return false;
#endif
}

void revealInExplorer(const QString &path)
{
#ifdef Q_OS_WIN
    if (QFileInfo(path).isFile()) {
        QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
        return;
    }
#endif
    openFolder(path);
}

void openFolder(const QString &path)
{
    const QString dir = QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

} // namespace r6::win
