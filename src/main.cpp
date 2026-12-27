// R6 STUDIO - Rainbow Six Siege configuration & sensitivity utility.

#include "app/AppContext.h"
#include "app/Profiling.h"
#include "app/SplashScreen.h"
#include "core/utilities/Paths.h"
#include "ui/widgets/Widgets.h"
#include "ui/MainWindow.h"
#include "ui/theme/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QIcon>
#include <QPointer>
#include <QStyleFactory>
#include <QTimer>
#include <algorithm>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

using namespace r6;

int main(int argc, char *argv[])
{
    profiling::startClock();
#ifdef Q_OS_WIN
    // Own taskbar identity, so Windows groups the app under the R6 STUDIO icon.
    SetCurrentProcessExplicitAppUserModelID(L"R6Studio.Desktop");
#endif
    // Other software sometimes sets these globally; they would make Qt load plugins of a different
    // Qt version instead of the ones shipped with R6 STUDIO ("no Qt platform plugin" on start).
    qunsetenv("QT_PLUGIN_PATH");
    qunsetenv("QT_QPA_PLATFORM_PLUGIN_PATH");
    if (!qEnvironmentVariable("QT_QPA_PLATFORM").startsWith(QLatin1String("windows")))
        qunsetenv("QT_QPA_PLATFORM");
    QApplication app(argc, argv);
    profiling::mark(QStringLiteral("QApplication created"));
    QApplication::setApplicationName(QStringLiteral("R6 STUDIO"));
    QApplication::setApplicationVersion(QStringLiteral(R6_SHOWN_VERSION));
    QApplication::setOrganizationName(QStringLiteral("R6 STUDIO"));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QIcon appIcon(QStringLiteral(":/assets/icons/app_icon.png"));
    for (int size : {16, 20, 24, 32, 40, 48, 64}) // drawn for the taskbar and title bar, where a shrunk picture turns grey
        appIcon.addFile(QStringLiteral(":/assets/icons/app/%1.png").arg(size));
    QApplication::setWindowIcon(appIcon);

    QFont font;
    for (const QString &f : QDir(QStringLiteral(":/assets/fonts")).entryList({QStringLiteral("*.ttf")}))
        QFontDatabase::addApplicationFont(QStringLiteral(":/assets/fonts/") + f);
    font.setFamilies({QStringLiteral("Sofia Sans R6"), QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI")});
    font.setPointSizeF(11);
    font.setHintingPreference(QFont::PreferNoHinting);
    QApplication::setFont(font);
    ui::installUnknownFieldTyping(&app); // typing into an "Unknown" number box replaces it

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("R6 STUDIO"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption dataDir(QStringLiteral("data-dir"), QStringLiteral("Use a different folder for user data."), QStringLiteral("dir"));
    QCommandLineOption capture(QStringLiteral("capture"), QStringLiteral("Save screenshots of every page into <dir> and exit."), QStringLiteral("dir"));
    QCommandLineOption theme(QStringLiteral("theme"), QStringLiteral("Start with a theme (viper, midnight, luxury, crimson, arctic, emerald, purple_haze, minimal)."),
                             QStringLiteral("id"));
    QCommandLineOption benchmark(QStringLiteral("benchmark"), QStringLiteral("Time UI operations, write a report to <file> and exit."), QStringLiteral("file"));
    parser.addOption(dataDir);
    parser.addOption(capture);
    parser.addOption(theme);
    parser.addOption(benchmark);
    QCommandLineOption cleanPc(QStringLiteral("simulate-clean-pc"),
                               QStringLiteral("Testing: behave as on a PC without Rainbow Six Siege (no game, no configuration files detected)."));
    parser.addOption(cleanPc);
    QCommandLineOption onlineOpt(QStringLiteral("online"), QStringLiteral("Development: show the online features even if no server is built in."));
    parser.addOption(onlineOpt);
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("An .ini, .r6preset, .json or image file to open."));
    parser.process(app);
    if (parser.isSet(dataDir))
        Paths::setDataDirOverride(parser.value(dataDir));
    if (parser.isSet(cleanPc))
        qputenv("R6STUDIO_SIMULATE_CLEAN_PC", "1");

    AppContext ctx;
    if (parser.isSet(onlineOpt))
        ctx.forceOnline();
    ctx.initialize();
    if (parser.isSet(theme))
        ctx.theme().setTheme(parser.value(theme));
    profiling::mark(QStringLiteral("context initialised (settings, theme, presets, pro db)"));

    QPointer<SplashScreen> splash = new SplashScreen;
    splash->show();
    splash->setStatus(QStringLiteral("Detecting Rainbow Six Siege..."));
    app.processEvents();
    profiling::mark(QStringLiteral("splash shown"));
    const QString benchmarkFile = parser.value(benchmark);

    MainWindow *window = nullptr;
    bool launched = false;
    const QString fileArg = parser.positionalArguments().value(0);
    const QString captureDir = parser.value(capture);
    const bool automated = !captureDir.isEmpty() || !benchmarkFile.isEmpty();

    if (automated)
        ctx.disableBackgroundUpdates();

    auto launch = [&] {
        if (launched)
            return;
        launched = true;
        profiling::mark(QStringLiteral("launch requested"));
        window = new MainWindow(ctx);
        profiling::mark(QStringLiteral("main window constructed"));
        window->setAttribute(Qt::WA_DeleteOnClose);
        if (ctx.settings().startMaximized && captureDir.isEmpty() && benchmarkFile.isEmpty())
            window->showMaximized();
        else
            window->show();
        window->repaint();
        profiling::mark(QStringLiteral("main window shown + first paint"));
        if (splash)
            splash->finish(window);
        if (!benchmarkFile.isEmpty()) {
            window->resize(1500, 940);
            QTimer::singleShot(500, window, [window, benchmarkFile] { window->runBenchmark(benchmarkFile); });
            return;
        }
        if (!captureDir.isEmpty()) {
            window->resize(1500, 940);
            window->captureScreenshots(captureDir);
            return;
        }
        QTimer::singleShot(250, window, [window, fileArg] {
            window->checkInterruptedOperations();
            if (!fileArg.isEmpty() && QFileInfo::exists(fileArg))
                window->openFile(fileArg);
        });
        // Prepare the other pages while the user is still looking at the first one.
        QTimer::singleShot(300, window, &MainWindow::prefetchPages);
    };

    QObject::connect(&ctx, &AppContext::discoveryChanged, &app, [] { profiling::mark(QStringLiteral("discovery finished")); },
                     Qt::SingleShotConnection);
    if (ctx.settings().rescanOnStartup || automated)
        ctx.rescan(); // runs on a worker thread; pages update when it reports
    if (automated) {
        // Screenshot / benchmark runs need detection results before they start.
        QObject::connect(&ctx, &AppContext::discoveryChanged, &app, launch, Qt::SingleShotConnection);
        QTimer::singleShot(8000, &app, launch); // safety net
    } else {
        // Normal start: build and show the window immediately, in parallel with detection.
        QTimer::singleShot(0, &app, launch);
    }
    return app.exec();
}
