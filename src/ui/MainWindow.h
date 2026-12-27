#pragma once

#include <QMainWindow>

namespace r6 {

class AppContext;
class AnimatedStack;
class BottomNavBar;
class BackgroundWidget;
class ToastManager;
class HomePage;
class IniManagerPage;
class SensitivityPage;
class ProSettingsPage;
class PresetsPage;
class AppearancePage;
class SettingsPage;
class CommunityPage;
class UpdatesPage;
class AboutPage;
class BuysPage;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(AppContext &ctx, QWidget *parent = nullptr);
    void showTab(int index, bool animate = true);
    void openFile(const QString &path);
    /// Developer aid: saves a PNG of every page into `dir`, then quits.
    void captureScreenshots(const QString &dir);
    /// Developer aid: times real UI operations, writes a report and quits.
    void runBenchmark(const QString &reportPath);
    void checkInterruptedOperations();
    /// Builds pages that have not been opened yet, one per idle slice.
    void prefetchPages();

protected:
    void closeEvent(QCloseEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    bool eventFilter(QObject *obj, QEvent *e) override;

private:
    void updateAttention();
    QWidget *pageAt(int index) const;
    int tabCount() const;
    QWidget *ensurePage(int index);

    AppContext &m_ctx;
    BackgroundWidget *m_bg;
    AnimatedStack *m_stack;
    BottomNavBar *m_nav;
    ToastManager *m_toasts;
    HomePage *m_home = nullptr;
    IniManagerPage *m_ini = nullptr;
    SensitivityPage *m_sens = nullptr;
    ProSettingsPage *m_pro = nullptr;
    PresetsPage *m_presets = nullptr;
    AppearancePage *m_appearance = nullptr;
    SettingsPage *m_settings = nullptr;
    UpdatesPage *m_updatesPage = nullptr;
    AboutPage *m_about = nullptr;
    CommunityPage *m_community = nullptr;
    BuysPage *m_buys = nullptr;
    bool m_framed = false;
    QList<QPair<QString, double>> m_constructTimes;
};

} // namespace r6
