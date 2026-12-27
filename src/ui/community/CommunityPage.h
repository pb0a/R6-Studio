#pragma once

#include "ui/community/FeedPage.h"

namespace r6 {

class IniDocument;

/// Settings files other players posted. They can be used or copied to your presets, never changed.
class CommunityPage : public FeedPage
{
    Q_OBJECT
public:
    explicit CommunityPage(AppContext &ctx, QWidget *parent = nullptr);

protected:
    QWidget *makeCard(const QJsonObject &post) override;
    void openForm() override;

private:
    /// Fetches a post's file and hands it over once it has been checked.
    void withFile(const QString &id, std::function<void(const IniDocument &)> use);
    void saveFile(const QString &id, const QString &username);
};

} // namespace r6
