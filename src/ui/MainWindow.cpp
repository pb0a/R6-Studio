#include "ui/MainWindow.h"

#include "app/AppContext.h"
#include "app/WindowsIntegration.h"
#include "core/ini/IniDiff.h"
#include "core/ini/IniDocument.h"
#include "core/online/Updates.h"
#include "ui/about/AboutPage.h"
#include "ui/appearance/AppearancePage.h"
#include "ui/buys/BuysPage.h"
#include "ui/community/CommunityPage.h"
#include "ui/dialogs/ApplyDialog.h"
#include "ui/dialogs/PlayerDetailDialog.h"
#include "ui/dashboard/HomePage.h"
#include "ui/dialogs/Dialogs.h"
#include "ui/ini_manager/IniManagerPage.h"
#include "ui/presets/PresetsPage.h"
#include "ui/pro_settings/ProSettingsPage.h"
#include "ui/sensitivity/SensitivityPage.h"
#include "ui/settings/SettingsPage.h"
#include "ui/theme/ThemeManager.h"
#include "ui/updates/UpdatesPage.h"
#include "ui/widgets/AnimatedStack.h"
#include "ui/widgets/BackgroundWidget.h"
#include "ui/widgets/BottomNavBar.h"
#include "ui/widgets/Toast.h"
#include "ui/widgets/Widgets.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QMimeData>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <functional>
#include <memory>
#include <QScreen>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>

namespace r6 {

namespace {
const QStringList kTabNames = {QStringLiteral("Home"),       QStringLiteral("Game files"), QStringLiteral("Sensitivity"), QStringLiteral("Best settings"),
                               QStringLiteral("Presets"),    QStringLiteral("Appearance"),  QStringLiteral("Settings"),    QStringLiteral("Updates"),    QStringLiteral("About"),
                               QStringLiteral("Community"),  QStringLiteral("Buys")};
} // namespace

MainWindow::MainWindow(AppContext &ctx, QWidget *parent) : QMainWindow(parent), m_ctx(ctx)
{
    setWindowTitle(QStringLiteral("R6 Studio"));
    setMinimumSize(1120, 720);
    setAcceptDrops(true); // drop .ini / presets / images anywhere on the window

    m_bg = new BackgroundWidget;
    setCentralWidget(m_bg);
    auto *root = new QVBoxLayout(m_bg);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- Tabs along the bottom (the order here is the order on screen; Ctrl+1... follow it)
    struct Entry { int tab; const char *icon; const char *label; const char *tip; };
    static const Entry entries[] = {
        {TabHome, "home", "Home", "Home"},
        {TabSensitivity, "crosshair", "Sensitivity", "Make it faster or slower"},
        {TabPro, "trophy", "Best settings", "What pros and content creators use"},
        {TabPresets, "layers", "Presets", "Your own saved settings"},
        {TabIni, "ini", "Game files", "Import, edit, compare and back up"},
        {TabCommunity, "globe", "Community", "Settings other players posted"},
        {TabBuys, "tag", "Recommended buys", "Recommended buys"},
        {TabAppearance, "palette", "Appearance", "Themes, colours, corners and backgrounds"},
        {TabSettings, "sliders", "Settings", "Settings"},
        {TabUpdates, "refresh", "Updates", "Get the newest version or go back"},
        {TabAbout, "question", "", "About R6 Studio"},
    };
    QList<BottomNavBar::Item> items;
    for (const Entry &e : entries) {
        if (e.tab >= tabCount())
            continue;
        const int number = int(items.size()) + 1;
        const QString tip = QString::fromLatin1(e.tip);
        items.append({e.tab, QString::fromLatin1(e.icon), QString::fromLatin1(e.label), e.tab == TabBuys ? QStringLiteral("Buys") : QString(), number > 9 ? tip : QStringLiteral("%1 (Ctrl+%2)").arg(tip).arg(number)});
        if (number > 9)
            continue;
        auto *sc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_0 + number)), this);
        connect(sc, &QShortcut::activated, this, [this, tab = e.tab] { showTab(tab); });
    }
    m_nav = new BottomNavBar(items);
    connect(m_nav, &BottomNavBar::currentChanged, this, [this](int tab) { showTab(tab); });
    connect(&m_ctx, &AppContext::navigateRequested, this, [this](int tab) { showTab(tab); });

    // ---- Pages: lightweight placeholders; real pages are built on first use (or right after
    // the window appears, see prefetchPages), so startup only pays for the page you land on.
    m_stack = new AnimatedStack;
    for (int i = 0; i < tabCount(); ++i)
        m_stack->addWidget(new QWidget);
    root->addWidget(m_stack, 1);
    root->addWidget(m_nav);

    // ---- Toasts
    m_toasts = new ToastManager(m_bg);
    m_toasts->setBottomOffset(BottomNavBar::kHeight + 84); // clear of the tabs and the action bar some pages have
    m_toasts->setDurationSeconds(m_ctx.settings().toastSeconds);
    connect(&m_ctx, &AppContext::notified, this, [this](int type, const QString &title, const QString &msg) {
        m_toasts->setDurationSeconds(m_ctx.settings().toastSeconds);
        m_toasts->show(static_cast<ToastType>(type), title, msg);
    });

    // ---- Shortcuts
    auto *f5 = new QShortcut(QKeySequence(Qt::Key_F5), this);
    connect(f5, &QShortcut::activated, &m_ctx, &AppContext::rescan);

    connect(&m_ctx, &AppContext::discoveryChanged, this, &MainWindow::updateAttention);
    connect(&m_ctx, &AppContext::scanningChanged, this, &MainWindow::updateAttention);
    connect(&m_ctx.updates(), &online::UpdateManager::changed, this, [this] {
        const auto s = m_ctx.updates().state();
        m_nav->setAttention(TabUpdates, s == online::UpdateManager::State::Available || s == online::UpdateManager::State::ReadyToRestart);
    });
    connect(&m_ctx.theme(), &ThemeManager::changed, this, [this] {
        if (m_framed)
            win::styleWindowFrame(this);
    });
    qApp->installEventFilter(this);

    // Restore geometry / starting tab.
    if (!m_ctx.settings().windowGeometry.isEmpty())
        restoreGeometry(m_ctx.settings().windowGeometry);
    else if (QScreen *s = QGuiApplication::primaryScreen()) {
        const QRect avail = s->availableGeometry();
        resize(std::min(1440, avail.width() - 80), std::min(900, avail.height() - 60));
        move(avail.center() - rect().center());
    }
    const int start = m_ctx.settings().rememberLastTab ? m_ctx.settings().lastTab : m_ctx.settings().startTab;
    showTab(start < tabCount() ? start : TabHome, false);
    if (start == TabUpdates && !m_ctx.settings().updateAutoCheck) // otherwise it looks by itself
        m_ctx.updates().check();
    updateAttention();
}

int MainWindow::tabCount() const { return TabCount; }

QWidget *MainWindow::pageAt(int index) const
{
    switch (index) {
    case TabHome: return m_home;
    case TabIni: return m_ini;
    case TabSensitivity: return m_sens;
    case TabPro: return m_pro;
    case TabPresets: return m_presets;
    case TabAppearance: return m_appearance;
    case TabSettings: return m_settings;
    case TabUpdates: return m_updatesPage;
    case TabAbout: return m_about;
    case TabCommunity: return m_community;
    case TabBuys: return m_buys;
    default: return nullptr;
    }
}

QWidget *MainWindow::ensurePage(int index)
{
    if (QWidget *existing = pageAt(index))
        return existing;
    QElapsedTimer clock;
    clock.start();
    QWidget *page = nullptr;
    switch (index) {
    case TabHome: page = m_home = new HomePage(m_ctx); break;
    case TabIni: page = m_ini = new IniManagerPage(m_ctx); break;
    case TabSensitivity: page = m_sens = new SensitivityPage(m_ctx); break;
    case TabPro: page = m_pro = new ProSettingsPage(m_ctx); break;
    case TabPresets: page = m_presets = new PresetsPage(m_ctx); break;
    case TabAppearance: page = m_appearance = new AppearancePage(m_ctx); break;
    case TabSettings: page = m_settings = new SettingsPage(m_ctx); break;
    case TabUpdates: page = m_updatesPage = new UpdatesPage(m_ctx); break;
    case TabAbout: page = m_about = new AboutPage(m_ctx); break;
    case TabCommunity: page = m_community = new CommunityPage(m_ctx); break;
    case TabBuys: page = m_buys = new BuysPage(m_ctx); break;
    default: return nullptr;
    }
    QWidget *placeholder = m_stack->widget(index);
    QWidget *current = m_stack->currentWidget();
    m_stack->insertWidget(index, page);
    m_stack->removeWidget(placeholder);
    placeholder->deleteLater();
    if (current && current != placeholder)
        m_stack->setCurrentWidget(current);
    m_ctx.theme().registerRoot(page);
    m_constructTimes.append({kTabNames.value(index), clock.nsecsElapsed() / 1e6});
    return page;
}

void MainWindow::prefetchPages()
{
    // Build the remaining pages one per idle slice so the first visit of every tab is instant.
    static const int order[] = {TabIni, TabSensitivity, TabPro, TabPresets, TabAppearance, TabSettings, TabUpdates, TabAbout, TabCommunity, TabBuys, TabHome};
    for (int tab : order) {
        if (tab < tabCount() && !pageAt(tab)) {
            ensurePage(tab);
            QTimer::singleShot(60, this, &MainWindow::prefetchPages);
            return;
        }
    }
}

void MainWindow::showTab(int index, bool animate)
{
    if (index < 0 || index >= tabCount())
        return;
    ensurePage(index);
    if (m_nav->current() != index || !animate)
        m_nav->setCurrent(index, animate);
    if (animate)
        m_stack->slideTo(index);
    else
        m_stack->setCurrentIndex(index);
    if (index == TabUpdates && animate) // the user pressed Updates: look right away
        m_ctx.updates().check();
    m_ctx.settings().lastTab = index;
    m_ctx.settingsEdited();
}

void MainWindow::updateAttention()
{
    if (!m_ctx.scanning())
        m_nav->setAttention(TabIni, m_ctx.targets().isEmpty());
}

void MainWindow::openFile(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("ini")) {
        m_ctx.openIniImport(path);
    } else if (ext == QLatin1String("r6preset") || ext == QLatin1String("json") || ext == QLatin1String("txt")) {
        showTab(TabPresets);
        QTimer::singleShot(0, this, [this, path] { m_presets->importFile(path); });
    } else if (ext == QLatin1String("png") || ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") || ext == QLatin1String("webp")) {
        showTab(TabAppearance);
        QTimer::singleShot(0, this, [this, path] { m_appearance->importBackground(path); });
    }
}

namespace {
QString droppableFile(const QMimeData *mime)
{
    static const QStringList ext = {QStringLiteral("ini"), QStringLiteral("r6preset"), QStringLiteral("json"), QStringLiteral("txt"),
                                    QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp")};
    if (!mime || !mime->hasUrls())
        return {};
    for (const QUrl &u : mime->urls())
        if (u.isLocalFile() && ext.contains(QFileInfo(u.toLocalFile()).suffix().toLower()))
            return u.toLocalFile();
    return {};
}
} // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (!droppableFile(e->mimeData()).isEmpty())
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    const QString file = droppableFile(e->mimeData());
    if (file.isEmpty())
        return;
    e->acceptProposedAction();
    openFile(file);
}

void MainWindow::checkInterruptedOperations()
{
    const auto pending = m_ctx.engine().pendingTransactions();
    for (const auto &tx : pending) {
        R6Dialog d(this, QStringLiteral("The last change was not finished"),
                   QStringLiteral("R6 Studio closed while changing these files, %1.")
                       .arg(tx.created.toString(QStringLiteral("d MMM yyyy HH:mm"))),
                   QStringLiteral("warning"));
        d.resize(640, 360);
        QStringList files;
        for (const QString &f : tx.files)
            files << QDir::toNativeSeparators(f);
        auto *list = new QPlainTextEdit(files.join(QLatin1Char('\n')));
        list->setReadOnly(true);
        d.body()->addWidget(list);
        auto *keep = d.addButton(QStringLiteral("Leave them"), QStringLiteral("ghost"));
        auto *restore = d.addButton(QStringLiteral("Put them back"), QStringLiteral("primary"));
        bool doRestore = false;
        connect(keep, &QPushButton::clicked, &d, &QDialog::reject);
        connect(restore, &QPushButton::clicked, &d, [&] {
            doRestore = true;
            d.accept();
        });
        d.exec();
        if (doRestore) {
            QStringList report;
            const bool ok = m_ctx.engine().recover(tx, &report);
            dialogs::message(this, ok ? QStringLiteral("Your files are back") : QStringLiteral("Some files could not be put back"),
                             ok ? QString()
                                : QStringLiteral("Put the others back under Game files, Backups."),
                             ok ? QStringLiteral("success") : QStringLiteral("error"), report.join(QLatin1Char('\n')));
            m_ctx.backupsEdited();
            m_ctx.rescan();
        } else {
            m_ctx.engine().discard(tx);
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (m_ini && m_ini->hasUnsavedEdits()
        && !dialogs::confirm(this, QStringLiteral("Quit without saving?"),
                             QStringLiteral("You have unsaved edits under Game files."), QStringLiteral("Quit"), true)) {
        e->ignore();
        return;
    }
    if (!m_ctx.waitingChange().isEmpty()
        && !dialogs::confirm(this, QStringLiteral("Quit before the change is made?"),
                             QStringLiteral("It waits for Siege to close. If you quit now, nothing changes."),
                             QStringLiteral("Quit"), true)) {
        e->ignore();
        return;
    }
    m_ctx.settings().windowGeometry = saveGeometry();
    m_ctx.saveNow();
    e->accept();
}

void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    if (!m_framed) {
        m_framed = true;
        win::styleWindowFrame(this);
        m_ctx.startupFinished();
    }
}

bool MainWindow::eventFilter(QObject *obj, QEvent *e)
{
    if (e->type() == QEvent::ToolTip && !m_ctx.settings().showTooltips)
        return true;
    return QMainWindow::eventFilter(obj, e);
}

void MainWindow::captureScreenshots(const QString &dir)
{
    // Developer aid: walks every page (and a few read-only flows) and saves PNGs. Never writes game files.
    QDir().mkpath(dir);
    struct Shot
    {
        int tab;
        int sub;
        QString name;
        std::function<void()> prepare;
    };
    auto dlg = std::make_shared<QPointer<QWidget>>();
    const auto primary = m_ctx.primaryTarget();
    QList<Shot> shots = {
        {TabHome, -1, QStringLiteral("01_home"), {}},
        {TabIni, 0, QStringLiteral("02_ini_import"), [this, primary] { if (primary) m_ini->importFile(primary->filePath); }},
        {TabIni, 0, QStringLiteral("02b_apply_dialog"), [this, dlg, primary] {
             if (!primary) return;
             const auto doc = IniDocument::load(primary->filePath, nullptr);
             if (!doc) return;
             auto *d = new ApplyDialog(m_ctx, IniDiff::valuesOf(*doc), QFileInfo(primary->filePath).fileName(),
                                       QStringLiteral("Put these settings in your game"), {}, false, this);
             d->setAttribute(Qt::WA_DeleteOnClose);
             d->show();
             *dlg = d;
         }},
        {TabIni, 1, QStringLiteral("03_ini_editor"), [dlg] { if (*dlg) (*dlg)->close(); }},
        {TabIni, 2, QStringLiteral("04_ini_compare"), {}},
        {TabIni, 3, QStringLiteral("05_ini_backups"), {}},
        {TabSensitivity, 0, QStringLiteral("05b_sens_dpi_unknown"), [this] {
             SensitivityProfile p = m_ctx.activeProfile();
             if (!p.horizontal)
                 p.horizontal = 10, p.vertical = 10, p.multiplier = 0.02;
             p.dpi.reset();
             m_sens->loadProfile(p, QStringLiteral("game settings (no DPI)"));
         }},
        {TabSensitivity, 0, QStringLiteral("06_sens_generator"), [this] {
             SensitivityProfile p = m_ctx.activeProfile();
             if (!p.dpi)
                 p.dpi = 800;
             if (!p.horizontal)
                 p.horizontal = 10, p.vertical = 10, p.multiplier = 0.02;
             m_sens->loadProfile(p, QStringLiteral("capture"));
             m_sens->runGenerate();
         }},
        {TabSensitivity, 0, QStringLiteral("06b_sens_result"), [this] { m_sens->runGenerate(); }},
        {TabSensitivity, 1, QStringLiteral("07_sens_multiplier"), {}},
        {TabPro, -1, QStringLiteral("09_pro"), {}},
        {TabPro, -1, QStringLiteral("09b_creator_detail"), [this, dlg] {
             for (const ProPlayer &p : m_ctx.pros().players()) {
                 if (p.category != profilecat::Creator)
                     continue;
                 auto *d = new PlayerDetailDialog(m_ctx, p, this);
                 d->setAttribute(Qt::WA_DeleteOnClose);
                 d->show();
                 *dlg = d;
                 break;
             }
         }},
        {TabPresets, -1, QStringLiteral("10_presets"), [dlg] { if (*dlg) (*dlg)->close(); }},
        {TabAppearance, -1, QStringLiteral("11_appearance"), {}},
        {TabAppearance, -1, QStringLiteral("11b_appearance_colours"), [this] {
             if (auto *tabs = m_appearance->findChild<ui::SegmentedControl *>())
                 tabs->setCurrent(1, true);
             m_ctx.theme().applyAccent(QColor(QStringLiteral("#ff4fa3"))); // shows the bar for unsaved colours
         }},
        {TabSettings, -1, QStringLiteral("12_settings"), [this] {
             if (auto *tabs = m_appearance->findChild<ui::SegmentedControl *>())
                 tabs->setCurrent(0, true);
             m_ctx.theme().resetTheme();
         }},
        {TabAbout, -1, QStringLiteral("12b_about"), {}},
        {TabHome, -1, QStringLiteral("13_theme_luxury"), [this] { m_ctx.theme().setTheme(QStringLiteral("luxury")); }},
        {TabPro, -1, QStringLiteral("14_theme_crimson"), [this] { m_ctx.theme().setTheme(QStringLiteral("crimson")); }},
        {TabSensitivity, 1, QStringLiteral("15_theme_emerald"), [this] { m_ctx.theme().setTheme(QStringLiteral("emerald")); }},
        {TabAppearance, -1, QStringLiteral("16_theme_daylight"), [this] { m_ctx.theme().setTheme(QStringLiteral("daylight")); }},
        {TabPro, -1, QStringLiteral("17_custom_theme_pro"), [this] {
             m_ctx.theme().setTheme(QStringLiteral("midnight"));
             m_ctx.theme().applyAccent(QColor(QStringLiteral("#ff4fa3")));
             m_ctx.theme().saveCustomTheme(QStringLiteral("Capture Pink"));
         }},
        {TabAppearance, -1, QStringLiteral("18_custom_theme_appearance"), {}},
        {TabUpdates, -1, QStringLiteral("12c_updates"), {}},
        {TabCommunity, -1, QStringLiteral("19_community"), {}},
        {TabCommunity, -1, QStringLiteral("19b_community_loaded"), {}},
        {TabBuys, -1, QStringLiteral("20_buys"), {}},
        {TabBuys, -1, QStringLiteral("20b_buys_loaded"), {}},
    };
    shots.removeIf([this](const Shot &s) { return s.tab >= tabCount(); });
    auto *index = new int(0);
    auto *timer = new QTimer(this);
    timer->setInterval(900);
    connect(timer, &QTimer::timeout, this, [this, shots, dir, index, timer, dlg] {
        if (*index > 0) {
            const Shot &prev = shots[*index - 1];
            QWidget *target = (*dlg && (*dlg)->isVisible()) ? dlg->data() : static_cast<QWidget *>(this);
            target->grab().save(QDir(dir).filePath(prev.name + QStringLiteral(".png")));
        }
        if (*index >= shots.size()) {
            timer->stop();
            delete index;
            QApplication::quit();
            return;
        }
        const Shot &s = shots[*index];
        showTab(s.tab, false);
        if (s.tab == TabIni && s.sub >= 0)
            m_ini->showSubTab(s.sub);
        if (s.tab == TabSensitivity && s.sub >= 0)
            m_sens->showSubTab(s.sub);
        if (s.prepare)
            s.prepare();
        ++*index;
    });
    timer->start();
}

} // namespace r6
