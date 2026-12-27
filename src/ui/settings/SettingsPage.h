#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QComboBox;

namespace r6 {

class AppContext;
namespace ui {
class ToggleSwitch;
}

class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsPage(AppContext &ctx, QWidget *parent = nullptr);

private:
    void sync();
    void exportData();
    void importData();

    AppContext &m_ctx;
    QLabel *m_games;
    QLineEdit *m_gameDir;
    ui::ToggleSwitch *m_autoDetect;
    QListWidget *m_dirs;
    QPushButton *m_removeDir;
    QPushButton *m_clearGame;
    QLabel *m_detected;
    ui::ToggleSwitch *m_rescanStartup;
    QLineEdit *m_backupDir;
    QSpinBox *m_maxBackups;
    QLabel *m_backupInfo;
    QComboBox *m_startTab;
    ui::ToggleSwitch *m_maximized;
    ui::ToggleSwitch *m_tooltips;
    ui::ToggleSwitch *m_confirmDelete;
    ui::ToggleSwitch *m_shareUse;
    ui::ToggleSwitch *m_findNames;
    QSpinBox *m_toastSecs;
    QLineEdit *m_exportDir;
    QComboBox *m_copyFormat;
    QComboBox *m_exportFormat;
    QLabel *m_shortcutState;
    ui::ToggleSwitch *m_assoc;
    QLabel *m_dataDir;
    bool m_syncing = false;
};

} // namespace r6
