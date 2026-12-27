#pragma once

#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace r6 {

class AppContext;
namespace ui {
class ToggleSwitch;
}

/// Updates: which version this is, a button that gets the newest one, and the earlier versions
/// to go back to. Only releases signed with R6 Studio's key are offered (see online::UpdateManager).
class UpdatesPage : public QWidget
{
    Q_OBJECT
public:
    explicit UpdatesPage(AppContext &ctx, QWidget *parent = nullptr);

private:
    void refresh();
    void refreshList();
    void addRow(const QString &title, const QString &notes, QWidget *right);
    /// Installs `version` and restarts. Asks first when it is not the newest.
    void use(const QString &version);
    /// Without a connection: the one version still on this PC.
    void useKept();
    void restart();

    AppContext &m_ctx;
    QLabel *m_issued;
    QLabel *m_status;
    QLabel *m_notes;
    QProgressBar *m_bar;
    QPushButton *m_check;
    QPushButton *m_update;
    QPushButton *m_restart;
    ui::ToggleSwitch *m_auto = nullptr;
    QWidget *m_earlier;
    QVBoxLayout *m_list = nullptr;
    bool m_canInstall = false;
    QString m_listKey;    ///< what the list shows now, so it is only rebuilt when that changes
    QString m_restartInto; ///< the user asked for this version: restart as soon as it is installed
};

} // namespace r6
