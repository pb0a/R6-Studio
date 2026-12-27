#pragma once

#include "core/ini/IniDocument.h"

#include <QMap>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QCheckBox;
class QTableWidget;
class QLabel;
class QPushButton;

namespace r6 {

class AppContext;

/// Table editor for a GameSettings.ini: search, category filter, verified-key
/// descriptions and validation, import/export, reset of supported values, and
/// saving through the backed-up apply pipeline.
class IniEditorView : public QWidget
{
    Q_OBJECT
public:
    explicit IniEditorView(AppContext &ctx, QWidget *parent = nullptr);
    void openFile(const QString &path);
    bool hasUnsavedChanges() const { return !m_edits.isEmpty(); }

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void refreshFiles();
    void load(const QString &path);
    void populate();
    void applyFilter();
    void showDetails();
    void updateButtons();
    void save();
    void revert();
    void exportAs();
    void importValues();
    void resetSupported();
    void setEdit(const QString &section, const QString &key, const QString &value);
    QString currentValue(const QString &section, const QString &key) const;
    bool isSiegeTarget() const;

    AppContext &m_ctx;
    QComboBox *m_file;
    QLineEdit *m_search;
    QComboBox *m_category;
    QCheckBox *m_verifiedOnly;
    QTableWidget *m_table;
    QLabel *m_detailTitle;
    QLabel *m_detailBody;
    QLabel *m_status;
    QPushButton *m_save;
    QPushButton *m_revert;
    QPushButton *m_export;
    QPushButton *m_reset;
    QPushButton *m_importVals;

    QString m_path;
    QString m_loadedHash;
    IniDocument m_doc;
    QMap<QString, QString> m_edits;   ///< "section\nkey" -> new value
    QMap<QString, QString> m_errors;  ///< "section\nkey" -> validation error
    bool m_populating = false;
};

} // namespace r6
