#include "ui/widgets/IniHighlighter.h"

#include "core/ini/SiegeKeys.h"
#include "ui/theme/ThemeManager.h"

namespace r6 {

IniHighlighter::IniHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc)
{
    if (auto *tm = ThemeManager::instance())
        connect(tm, &ThemeManager::changed, this, &QSyntaxHighlighter::rehighlight);
}

void IniHighlighter::highlightBlock(const QString &text)
{
    auto *tm = ThemeManager::instance();
    if (!tm)
        return;
    const QString t = text.trimmed();
    QTextCharFormat fmt;
    if (t.startsWith(QLatin1Char(';')) || t.startsWith(QLatin1Char('#'))) {
        fmt.setForeground(tm->color(ColorRole::TextSecondary));
        fmt.setFontItalic(true);
        setFormat(0, text.size(), fmt);
        return;
    }
    if (t.startsWith(QLatin1Char('['))) {
        fmt.setForeground(tm->color(ColorRole::PrimaryAccent));
        fmt.setFontWeight(QFont::Bold);
        setFormat(0, text.size(), fmt);
        return;
    }
    const int eq = text.indexOf(QLatin1Char('='));
    if (eq > 0) {
        const QString key = text.left(eq).trimmed();
        QTextCharFormat keyFmt;
        keyFmt.setForeground(findVerifiedKey(key) ? tm->color(ColorRole::Text) : tm->color(ColorRole::TextSecondary));
        if (findVerifiedKey(key))
            keyFmt.setFontWeight(QFont::DemiBold);
        setFormat(0, eq, keyFmt);
        QTextCharFormat eqFmt;
        eqFmt.setForeground(tm->color(ColorRole::TextSecondary));
        setFormat(eq, 1, eqFmt);
        QTextCharFormat valFmt;
        valFmt.setForeground(tm->color(ColorRole::SecondaryAccent));
        setFormat(eq + 1, text.size() - eq - 1, valFmt);
    } else {
        fmt.setForeground(tm->color(ColorRole::Warning));
        setFormat(0, text.size(), fmt);
    }
}

} // namespace r6
