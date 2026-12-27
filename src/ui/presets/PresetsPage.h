#pragma once

#include "core/presets/PresetStore.h"

#include <QWidget>

class QLineEdit;
class QComboBox;
class QFrame;
class QLabel;
class QTableWidget;
class QVBoxLayout;

namespace r6 {

class AppContext;
namespace ui { class PageHeader; }

/// Saved sets of values: a table of presets with the selected one opened on the right.
/// Create, import (INI/JSON/text), export, edit, favourite, copy, load into the calculator and
/// put into the game. Settings of pros, creators and the community are copied here to change them.
class PresetsPage : public QWidget
{
    Q_OBJECT
public:
    explicit PresetsPage(AppContext &ctx, QWidget *parent = nullptr);
    void importFile(const QString &path);

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void rebuildFilters();
    void rebuild();
    QList<Preset> filtered() const;
    QString idAt(int row) const;
    void select(const QString &id);
    void showMenu(const QString &id, const QPoint &pos);
    void openPreset(const QString &id);
    void applyPreset(const QString &id);
    void createPreset();
    void editPreset(const QString &id);
    void deletePreset(const QString &id);
    void renamePreset(const QString &id);
    void toggleFavorite(const QString &id);

    AppContext &m_ctx;
    ui::PageHeader *m_header;
    QWidget *m_exportAll;
    QWidget *m_list;       ///< search, table and details; hidden while there are no presets
    QWidget *m_welcome;    ///< shown instead
    QLineEdit *m_search;
    QComboBox *m_category;
    QComboBox *m_sort;
    QTableWidget *m_table;
    QLabel *m_empty;
    QFrame *m_detail;
    QVBoxLayout *m_detailBody;
    QString m_selected;
    bool m_filling = false;
};

} // namespace r6
