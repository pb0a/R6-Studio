#pragma once

#include "core/backup/BackupManager.h"

#include <QWidget>
#include <optional>

class QComboBox;
class QTableWidget;
class QFrame;
class QLabel;
class QPushButton;

namespace r6 {

class AppContext;

/// Lists every backup R6 STUDIO made; restore, compare, open or delete them.
class BackupsView : public QWidget
{
    Q_OBJECT
public:
    explicit BackupsView(AppContext &ctx, QWidget *parent = nullptr);
    void refresh();

Q_SIGNALS:
    void compareRequested(const QString &sourceA, const QString &sourceB);
    void openInEditorRequested(const QString &path);

private:
    std::optional<BackupEntry> selected() const;
    void updateButtons();
    void restoreSelected();
    void deleteSelected();
    void backupNow();

    AppContext &m_ctx;
    QComboBox *m_filter;
    QTableWidget *m_table;
    QFrame *m_bar;
    QLabel *m_summary;
    QPushButton *m_restore;
    QPushButton *m_compare;
    QPushButton *m_delete;
    QPushButton *m_reveal;
};

} // namespace r6
