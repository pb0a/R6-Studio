#pragma once

#include "core/backup/LastChange.h"

#include <QWidget>

class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace r6 {

class AppContext;
namespace ui {
class ScopeBars;
}

/// Home: at most one line from the maker, your sensitivity and screen, whether every account uses them, pros who turn like you,
/// and the last change with an undo.
class HomePage : public QWidget
{
    Q_OBJECT
public:
    explicit HomePage(AppContext &ctx, QWidget *parent = nullptr);

private:
    QWidget *panel(const QString &title, QVBoxLayout *&body);
    void refreshNews();
    void refreshProfile();
    void refreshScreen();
    void refreshAccounts();
    void refreshPros();
    void refreshLastChange();
    void editValues();
    void readFromGame();
    void undoLastChange();
    void renameAccount(const QString &filePath);

    AppContext &m_ctx;
    QFrame *m_news;
    QHBoxLayout *m_newsBody;
    QLabel *m_travel;
    QLabel *m_travelText;
    QLabel *m_source;
    QLabel *m_dpi;
    QLabel *m_horizontal;
    QLabel *m_vertical;
    QLabel *m_multiplier;
    QLabel *m_fov;
    QLabel *m_resolution;
    QLabel *m_aspect;
    QLabel *m_window;
    QLabel *m_scopeText;
    ui::ScopeBars *m_scopes;
    QPushButton *m_main;
    QVBoxLayout *m_accounts;
    QVBoxLayout *m_pros;
    QVBoxLayout *m_change;
    std::optional<LastChange> m_lastChange;
};

} // namespace r6
