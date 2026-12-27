#pragma once

#include "core/pro_settings/ProDatabase.h"

#include <QWidget>

class QLineEdit;
class QComboBox;
class QLabel;
class QFrame;
class QTableWidget;
class QVBoxLayout;

namespace r6 {

class AppContext;
namespace ui {
class PageHeader;
class SegmentedControl;
}

/// Best settings: one table of pros, content creators and players the user added, with the user's
/// own row among them, and the selected player compared with the user next to it. Other people's
/// settings are read-only: they can be used, or copied to the presets and changed there.
class ProSettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit ProSettingsPage(AppContext &ctx, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void rebuild();
    /// The chosen group: a category, the favourites, or empty for everyone.
    QString group() const;
    /// The players of the group that match the search, in the chosen order.
    QList<ProPlayer> filtered() const;
    QString idAt(int row) const;
    void select(const QString &id);
    void openPlayer(const QString &id);
    void showContextMenu(const QString &id, const QPoint &pos);
    void copyToPresets(const ProPlayer &p);
    void importList();
    void saveList();
    void addProfileFromFile();
    void addCustomProfile();
    void editProfile(const QString &id);
    void deleteProfile(const QString &id);

    AppContext &m_ctx;
    ui::PageHeader *m_header;
    QLineEdit *m_search;
    ui::SegmentedControl *m_show;
    QStringList m_groups; ///< what each part of m_show shows
    QComboBox *m_sort;
    QTableWidget *m_table;
    QLabel *m_empty;
    QFrame *m_detail;
    QVBoxLayout *m_detailBody;
    QString m_selected;
    bool m_filling = false;
};

} // namespace r6
