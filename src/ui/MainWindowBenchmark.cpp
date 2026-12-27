// Developer benchmark: measures real UI operations inside the running application.
// Every measurement forces a synchronous repaint so it includes layout + painting cost.
// Started with:  R6Studio.exe --benchmark <report.txt> --data-dir <scratch>

#include "app/AppContext.h"
#include "core/backup/BackupManager.h"
#include "core/file_manager/ConfigDiscovery.h"
#include "core/ini/ApplyEngine.h"
#include "core/ini/IniDiff.h"
#include "core/utilities/FileUtil.h"
#include "app/Profiling.h"
#include "ui/MainWindow.h"
#include "ui/appearance/AppearancePage.h"
#include "ui/ini_manager/IniManagerPage.h"
#include "ui/pro_settings/ProSettingsPage.h"
#include "ui/sensitivity/SensitivityPage.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/AnimatedStack.h"
#include "ui/widgets/BottomNavBar.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QPainter>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <numeric>

namespace r6 {

namespace {

struct Stat
{
    QString name;
    QList<double> samples;
    double avg() const { return samples.isEmpty() ? 0 : std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size(); }
    double max() const { return samples.isEmpty() ? 0 : *std::max_element(samples.begin(), samples.end()); }
};

void settle()
{
    // Let deferred work (timers at 0, posted events, deleteLater) run, like the real event loop would.
    // processEvents() alone never runs deferred deletes, so flush them explicitly.
    for (int i = 0; i < 3; ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

} // namespace

void MainWindow::runBenchmark(const QString &reportPath)
{
    QList<Stat> stats;
    auto measure = [&](const QString &name, int reps, const std::function<void(int)> &fn) {
        Stat s{name, {}};
        for (int i = 0; i < reps; ++i) {
            settle();
            QElapsedTimer t;
            t.start();
            fn(i);
            repaint(); // synchronous full-window paint
            s.samples << t.nsecsElapsed() / 1e6;
        }
        settle();
        stats << s;
    };

    const bool animations = m_ctx.settings().appearance.animations;
    m_ctx.settings().appearance.animations = false;

    // 1. Tab switching (instant path), first visit and repeat visits.
    for (int round = 0; round < 3; ++round)
        for (int tab = 0; tab < tabCount(); ++tab)
            measure(QStringLiteral("tab switch -> %1 (round %2)").arg(tab).arg(round + 1), 1, [&](int) { showTab(tab, false); });

    // 2. Animated tab switch: synchronous cost of starting the transition (snapshots etc.).
    m_ctx.settings().appearance.animations = true;
    for (int tab = 0; tab < tabCount(); ++tab)
        measure(QStringLiteral("animated switch start -> %1").arg(tab), 1, [&](int) {
            showTab(tab, true);
        });
    QElapsedTimer wait;
    wait.start();
    while (m_stack->isAnimating() && wait.elapsed() < 2000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    m_ctx.settings().appearance.animations = false;

    // 3. Theme switching (on a heavy page).
    showTab(TabPro, false);
    const QStringList themes = {QStringLiteral("luxury"), QStringLiteral("crimson"), QStringLiteral("arctic"), QStringLiteral("midnight")};
    measure(QStringLiteral("theme switch (Pro tab visible)"), themes.size(), [&](int i) { m_ctx.theme().setTheme(themes[i]); });
    showTab(TabAppearance, false);
    measure(QStringLiteral("theme switch (Appearance tab visible)"), themes.size(), [&](int i) { m_ctx.theme().setTheme(themes[i]); });

    // 3a. Pages that were hidden during a theme change restyle when they are next shown: measure that cost too.
    m_ctx.theme().setTheme(QStringLiteral("emerald"));
    measure(QStringLiteral("first tab switch after a theme change"), tabCount(), [&](int i) { showTab(i, false); });
    m_ctx.theme().setTheme(QStringLiteral("midnight"));

    // 3b. Share of a theme change spent in ThemeManager::changed listeners (the rest is per-page style sheets).
    //     (No app-wide style sheet is ever set: that would slow down every later measurement.)
    measure(QStringLiteral("  part: ThemeManager::changed listeners only"), 3, [&](int) { Q_EMIT m_ctx.theme().changed(); });

    // 4. Single colour change (what a swatch click does).
    const QList<QColor> colors = {QColor("#14b8a6"), QColor("#ec4899"), QColor("#f97316"), QColor("#84cc16"), QColor("#3b82f6")};
    measure(QStringLiteral("accent colour change"), colors.size(), [&](int i) { m_ctx.theme().setOverride(ColorRole::PrimaryAccent, colors[i]); });
    m_ctx.theme().clearAllOverrides();

    // 5. Card opacity slider ticks (every tick used to re-apply the style sheet).
    BackgroundSettings bg = m_ctx.settings().appearance.background;
    measure(QStringLiteral("card opacity slider tick"), 10, [&](int i) { m_ctx.theme().setCardOpacity(0.6 + i * 0.03); });

    // 6. Background image: import a 4K image, then opacity/dim changes.
    const QString img = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("r6_bench_bg.png"));
    {
        QImage big(3840, 2160, QImage::Format_RGB32);
        QPainter p(&big);
        QLinearGradient g(0, 0, 3840, 2160);
        g.setColorAt(0, QColor("#1e3a8a"));
        g.setColorAt(1, QColor("#9d174d"));
        p.fillRect(big.rect(), g);
        for (int i = 0; i < 400; ++i)
            p.fillRect((i * 97) % 3840, (i * 53) % 2160, 60, 60, QColor::fromHsv((i * 13) % 360, 200, 200));
        p.end();
        big.save(img);
    }
    showTab(TabHome, false);
    measure(QStringLiteral("background set (4K, blur 12)"), 1, [&](int) {
        BackgroundSettings b;
        b.path = img;
        b.blur = 12;
        m_ctx.theme().setBackground(b);
    });
    measure(QStringLiteral("background opacity change"), 5, [&](int i) {
        BackgroundSettings b = m_ctx.settings().appearance.background;
        b.opacity = 0.3 + i * 0.1;
        m_ctx.theme().setBackground(b);
    });
    measure(QStringLiteral("background blur change"), 3, [&](int i) {
        BackgroundSettings b = m_ctx.settings().appearance.background;
        b.blur = 6 + i * 6;
        m_ctx.theme().setBackground(b);
    });
    m_ctx.theme().setBackground(bg);
    QFile::remove(img);

    // 7. Data-heavy page refreshes.
    showTab(TabPro, false);
    measure(QStringLiteral("pro settings full refresh"), 3, [&](int) { Q_EMIT m_ctx.prosChanged(); });
    measure(QStringLiteral("pro favourite toggle"), 3, [&](int) {
        const QString id = m_ctx.pros().players().first().id;
        m_ctx.setFavoritePro(id, !m_ctx.isFavoritePro(id));
    });
    if (const auto primary = m_ctx.primaryTarget()) {
        showTab(TabIni, false);
        measure(QStringLiteral("INI import + preview"), 3, [&](int) { m_ini->importFile(primary->filePath); });
    }
    showTab(TabSensitivity, false);
    measure(QStringLiteral("sensitivity generate"), 5, [&](int) { m_sens->runGenerate(); });

    // 8. Functional checks: entering a mouse DPI the way a user does (click into "Unknown", type).
    QStringList checks;
    auto check = [&](const QString &name, bool ok) { checks << QStringLiteral("%1  %2").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name); };
    auto waitMs = [](int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    auto typeInto = [](QWidget *target, const QString &text) {
        for (const QChar c : text) {
            const int key = c.isDigit() ? Qt::Key_0 + c.digitValue() : int(c.unicode());
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(c));
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(target, &press);
            QCoreApplication::sendEvent(target, &release);
        }
    };
    {
        showTab(TabSensitivity, false);
        m_sens->showSubTab(0);
        m_ctx.settings().mouseDpi.reset();
        SensitivityProfile noDpi;
        noDpi.horizontal = 10;
        noDpi.vertical = 10;
        noDpi.multiplier = 0.02;
        m_sens->loadProfile(noDpi, QStringLiteral("check"));
        settle();
        auto *dpi = m_sens->findChild<QSpinBox *>(QStringLiteral("dpiField"));
        auto *prompt = m_sens->findChild<QWidget *>(QStringLiteral("dpiPrompt"));
        check(QStringLiteral("Sensitivity: DPI box shows \"Unknown\" for a configuration without DPI"), dpi && dpi->text() == QStringLiteral("Unknown"));
        check(QStringLiteral("Sensitivity: \"What DPI does your mouse use?\" prompt is shown"), prompt && prompt->isVisible());
        if (dpi) {
            auto *edit = dpi->findChild<QLineEdit *>();
            const QPointF pt(edit->width() / 2.0, edit->height() / 2.0);
            QMouseEvent press(QEvent::MouseButtonPress, pt, edit->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, pt, edit->mapToGlobal(pt), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(edit, &press);
            QCoreApplication::sendEvent(edit, &release);
            settle();
            edit->deselect();
            edit->setCursorPosition(3); // worst case: the text cursor sits inside "Unknown"
            typeInto(dpi, QStringLiteral("800"));
            settle();
            check(QStringLiteral("Sensitivity: clicking into \"Unknown\" and typing 800 sets DPI 800 (got \"%1\")").arg(dpi->text()), dpi->value() == 800);
            waitMs(900);
            check(QStringLiteral("Sensitivity: typed DPI is remembered as your mouse DPI"), m_ctx.mouseDpi() == 800);
            check(QStringLiteral("Sensitivity: prompt hides once DPI is known"), prompt && !prompt->isVisible());
            const qsizetype before = m_ctx.settings().history.size();
            m_sens->runGenerate();
            settle();
            check(QStringLiteral("Sensitivity: Generate works after entering DPI"), m_ctx.settings().history.size() == before + 1);
            m_sens->loadProfile(noDpi, QStringLiteral("check 2"));
            settle();
            check(QStringLiteral("Sensitivity: next configuration without DPI uses the remembered 800"), dpi->value() == 800);

            m_ctx.settings().mouseDpi.reset();
            m_sens->loadProfile(noDpi, QStringLiteral("check 3"));
            settle();
            QPushButton *chip = nullptr;
            for (QPushButton *b : prompt->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("1600"))
                    chip = b;
            if (chip)
                chip->click();
            waitMs(900);
            check(QStringLiteral("Sensitivity: quick-pick 1600 sets and remembers DPI 1600"), dpi->value() == 1600 && m_ctx.mouseDpi() == 1600);
            const qsizetype before2 = m_ctx.settings().history.size();
            m_ctx.settings().mouseDpi.reset();
            m_sens->loadProfile(noDpi, QStringLiteral("check 4"));
            settle();
            m_sens->runGenerate(); // no DPI: must point at the DPI box instead of failing
            settle();
            check(QStringLiteral("Sensitivity: Generate without DPI asks for it (no result, prompt shown)"),
                  m_ctx.settings().history.size() == before2 && prompt->isVisible());
        }
        // Any other "Unknown" number box accepts typing too (FOV in the same form: 59 = Unknown).
        QSpinBox *fov = nullptr;
        for (QSpinBox *s : m_sens->findChildren<QSpinBox *>())
            if (s->minimum() == 59 && s->maximum() == 90)
                fov = s;
        if (fov) {
            fov->setValue(59);
            typeInto(fov, QStringLiteral("84"));
            check(QStringLiteral("Other \"Unknown\" boxes (FOV): typing 84 works (got \"%1\")").arg(fov->text()), fov->value() == 84);
        } else {
            check(QStringLiteral("Other \"Unknown\" boxes (FOV): field found"), false);
        }
    }

    // 9. Apply through the app's own services when the game folder was set to the settings folder
    //    (the reported bug). Uses copies of a real GameSettings.ini in a scratch "My Games" tree;
    //    the user's own files are only read.
    if (const auto primary = m_ctx.primaryTarget()) {
        QByteArray original;
        QString err;
        if (fileutil::readAll(primary->filePath, &original, &err)) {
            const QString root = QDir::temp().filePath(QStringLiteral("r6studio-apply-check-%1/Users/Some Player/Documents/My Games/Rainbow Six - Siege")
                                                           .arg(QCoreApplication::applicationPid()));
            QStringList files;
            for (const QString &profile : {QStringLiteral("11111111-2222-4333-8444-555555555555"), QStringLiteral("aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee")}) {
                const QString f = root + QLatin1Char('/') + profile + QStringLiteral("/GameSettings.ini");
                QDir().mkpath(QFileInfo(f).absolutePath());
                QFile out(f);
                if (out.open(QIODevice::WriteOnly) && out.write(original) == original.size())
                    files << f;
            }
            const QString savedGameDir = m_ctx.settings().manualGameDir;
            m_ctx.settings().manualGameDir = root; // the wrong setting, as earlier versions allowed
            ApplyOptions opt;
            opt.protectedDirs = m_ctx.protectedDirs();
            opt.onlyExistingKeys = true;
            check(QStringLiteral("Apply: the settings folder is in the protected list (reproduces the reported setup)"),
                  std::any_of(opt.protectedDirs.begin(), opt.protectedDirs.end(), [&](const QString &d) { return fileutil::samePath(d, root); }));
            const auto values = IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=13\nMousePitchSensitivity=13\n")));
            const ApplyPlan plan = m_ctx.engine().plan(values, files, opt);
            QStringList planErrors;
            for (const auto &t : plan.targets)
                if (!t.ok)
                    planErrors << t.error;
            check(QStringLiteral("Apply: both profile files are accepted as editable%1").arg(planErrors.isEmpty() ? QString() : QStringLiteral(" (") + planErrors.join(QStringLiteral("; ")) + QLatin1Char(')')),
                  files.size() == 2 && plan.allOk());
            const ApplyResult res = m_ctx.engine().execute(plan, opt);
            bool written = res.success, preserved = true, backedUp = true;
            for (const ApplyFileResult &f : res.files) {
                QByteArray now;
                fileutil::readAll(f.path, &now, nullptr);
                const IniDocument doc = IniDocument::fromBytes(now);
                written &= doc.findValue(QStringLiteral("MouseYawSensitivity")).value_or(QString()) == QStringLiteral("13");
                // Every line except the two changed ones is byte-identical to the original.
                const QList<QByteArray> a = original.split('\n'), b = now.split('\n');
                int diff = a.size() == b.size() ? 0 : 99;
                for (int i = 0; diff < 99 && i < a.size(); ++i)
                    diff += a[i] != b[i];
                preserved &= diff <= 2;
                const auto entry = m_ctx.backups().find(f.backupId);
                QByteArray backup;
                backedUp &= entry && fileutil::readAll(entry->backupPath, &backup, nullptr) && backup == original;
            }
            check(QStringLiteral("Apply: sensitivity written and verified in both profiles%1").arg(res.success ? QString() : QStringLiteral(" (") + res.message + QLatin1Char(')')), written);
            check(QStringLiteral("Apply: all other settings, comments and line endings unchanged"), preserved);
            check(QStringLiteral("Apply: a verified backup of each original exists"), backedUp);
            m_ctx.settings().manualGameDir = savedGameDir;
            QDir(QDir::temp().filePath(QStringLiteral("r6studio-apply-check-%1").arg(QCoreApplication::applicationPid()))).removeRecursively();
        }
    }

    // 10. Report.
    m_ctx.settings().appearance.animations = animations;
    QFile f(reportPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f);
        out << "R6 Studio benchmark\n";
        out << "process start -> main(): " << QString::number(profiling::processToMainMs(), 'f', 1) << " ms\n";
        for (const auto &m : profiling::marks())
            out << "  [startup] " << m.first << ": " << QString::number(m.second, 'f', 1) << " ms\n";
        for (const auto &c : m_constructTimes)
            out << "  [construct] " << c.first << ": " << QString::number(c.second, 'f', 1) << " ms\n";
        for (const Stat &s : stats)
            out << QStringLiteral("%1: avg %2 ms, max %3 ms (n=%4)\n").arg(s.name).arg(s.avg(), 0, 'f', 1).arg(s.max(), 0, 'f', 1).arg(s.samples.size());
        const auto mem = profiling::memoryMb();
        out << "widgets alive: " << QApplication::allWidgets().size() << "\n";
        out << "memory: working set " << QString::number(mem.first, 'f', 1) << " MB, private " << QString::number(mem.second, 'f', 1) << " MB\n";
        out << "checks:\n";
        for (const QString &c : checks)
            out << "  " << c << "\n";
    }
    const bool failed = std::any_of(checks.begin(), checks.end(), [](const QString &c) { return c.startsWith(QLatin1String("FAIL")); });
    QTimer::singleShot(0, qApp, [failed] { QCoreApplication::exit(failed ? 3 : 0); });
}

} // namespace r6
