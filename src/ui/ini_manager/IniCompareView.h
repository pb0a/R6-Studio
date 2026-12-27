#pragma once

#include "core/ini/IniDocument.h"

#include <QWidget>
#include <optional>

class QComboBox;
class QLineEdit;
class QCheckBox;
class QTableWidget;
class QLabel;

namespace r6 {

class AppContext;

/// Side-by-side comparison of two INI files (detected configs, backups or any file).
class IniCompareView : public QWidget
{
    Q_OBJECT
public:
    explicit IniCompareView(AppContext &ctx, QWidget *parent = nullptr);
    /// Sources are "file:<path>" or "backup:<id>".
    void setSources(const QString &a, const QString &b);

private:
    void refreshSources();
    void compareNow();
    void handleBrowse(QComboBox *combo);
    std::optional<IniDocument> loadSource(const QString &source, QString *error) const;
    QString labelFor(const QString &source) const;

    AppContext &m_ctx;
    QComboBox *m_a;
    QComboBox *m_b;
    QLineEdit *m_search;
    QComboBox *m_category;
    QCheckBox *m_onlyDiff;
    QTableWidget *m_table;
    QLabel *m_summary;
    QStringList m_extraFiles;
};

} // namespace r6
