#pragma once

#include "ui/community/FeedPage.h"

namespace r6 {

/// Gear players recommend: a picture, why it is good, and a link to buy it.
class BuysPage : public FeedPage
{
    Q_OBJECT
public:
    explicit BuysPage(AppContext &ctx, QWidget *parent = nullptr);

protected:
    QWidget *makeCard(const QJsonObject &post) override;
    void openForm() override;

private:
    void openDetails(const QJsonObject &post);
    /// Opens the shop in the browser; the button always names the site the link really goes to.
    QPushButton *shopButton(const QJsonObject &post, const QString &variant = QString());
};

} // namespace r6
