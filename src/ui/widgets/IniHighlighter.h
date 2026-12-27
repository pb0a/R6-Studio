#pragma once

#include <QSyntaxHighlighter>

namespace r6 {

/// INI syntax colouring for previews: sections, verified Siege keys, other keys, values and comments.
class IniHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit IniHighlighter(QTextDocument *doc);
protected:
    void highlightBlock(const QString &text) override;
};

} // namespace r6
