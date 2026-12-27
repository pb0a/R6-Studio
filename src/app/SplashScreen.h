#pragma once

#include <QWidget>

class QLabel;

namespace r6 {

/// Startup screen: the icon and what is happening while configurations are detected.
class SplashScreen : public QWidget
{
    Q_OBJECT
public:
    SplashScreen();
    void setStatus(const QString &text);
    /// Fades out once `main` is visible.
    void finish(QWidget *main);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QLabel *m_status;
};

} // namespace r6
