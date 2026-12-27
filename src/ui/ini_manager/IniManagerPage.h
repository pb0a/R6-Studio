#pragma once

#include "core/file_manager/ConfigDiscovery.h"
#include "core/ini/IniDocument.h"
#include "core/ini/IniValidator.h"

#include <QSet>
#include <QWidget>
#include <optional>

class QLabel;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QComboBox;
class QCheckBox;
class QFrame;
class QScrollArea;
class QVBoxLayout;

namespace r6 {

class AppContext;
class IniEditorView;
class IniCompareView;
class BackupsView;
namespace ui {
class SegmentedControl;
class DropZone;
}

/// Game files: take settings from a file into any account, setting by setting; plus the
/// editor, comparison and backups.
class IniManagerPage : public QWidget
{
    Q_OBJECT
public:
    explicit IniManagerPage(AppContext &ctx, QWidget *parent = nullptr);
    void importFile(const QString &path);
    void showSubTab(int index);
    bool hasUnsavedEdits() const;

private:
    QWidget *buildImportView();
    void replaceSubView(int index, QWidget *view);
    IniEditorView *editor();
    IniCompareView *compareView();
    BackupsView *backupsView();
    void refreshTargets();
    void refreshPreview();
    void refreshRecent();
    void showFileState();
    void showFileMenu();
    void showRawFile();
    void showAccountMenu(const ConfigTarget &t, QWidget *button);
    void updateBar();
    void saveAsPreset();
    void clearImport();
    void applyImport();

    AppContext &m_ctx;
    ui::SegmentedControl *m_tabs;
    QStackedWidget *m_stack;

    // The file
    ui::DropZone *m_drop;
    QPushButton *m_choose;
    QPushButton *m_fileMenu;
    QPushButton *m_remove;
    QLabel *m_issues;
    QStackedWidget *m_body;
    QWidget *m_intro;
    QLabel *m_recentTitle;
    QVBoxLayout *m_recent;
    // What is different
    QLabel *m_title;
    QLabel *m_rest;
    QComboBox *m_category;
    QCheckBox *m_showAll;
    QTableWidget *m_changes;
    // Where it goes
    QLabel *m_accountsTitle;
    QPushButton *m_tickAll;
    QScrollArea *m_accountScroll;
    QVBoxLayout *m_accounts;
    QFrame *m_bar;
    QLabel *m_barText;
    QPushButton *m_savePreset;
    QPushButton *m_apply;

    std::optional<IniDocument> m_import;
    QString m_importPath;
    ValidationReport m_report;
    QSet<QString> m_different; ///< settings that differ in at least one ticked account
    QSet<QString> m_skipped;   ///< settings the user does not want from this file
    bool m_filling = false;

    IniEditorView *m_editor = nullptr;
    IniCompareView *m_compare = nullptr;
    BackupsView *m_backupsView = nullptr;
};

} // namespace r6
