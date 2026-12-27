#pragma once

#include <QWidget>

namespace r6 {

class AppContext;

/// The "?" tab: who made R6 Studio, and where to find them.
class AboutPage : public QWidget
{
    Q_OBJECT
public:
    explicit AboutPage(AppContext &ctx, QWidget *parent = nullptr);
};

} // namespace r6
