#pragma once

#include "core/presets/PresetStore.h"
#include "core/pro_settings/ProDatabase.h"
#include "ui/dialogs/Dialogs.h"

class QLineEdit;

namespace r6 {

class AppContext;
class IniDocument;
class ProfileForm;

namespace proinfo {
/// Where the values come from and when: "ProSettings.net, 26 Oct 2026".
QString source(const ProPlayer &p);
}

/// Shared actions for any sensitivity configuration (pro player, preset, generated result).
namespace profileactions {
void copy(AppContext &ctx, const SensitivityProfile &p, const QString &title);
void exportPreset(AppContext &ctx, QWidget *parent, const Preset &p);
/// Other people's settings are read-only. This puts a copy among the user's presets, where it can be changed.
void copyToPresets(AppContext &ctx, Preset p);
/// The same for a whole settings file.
void copyFileToPresets(AppContext &ctx, const IniDocument &doc, const QString &name, const QString &origin, const QString &category, int dpi = 0);
void saveAsPreset(AppContext &ctx, QWidget *parent, const SensitivityProfile &p, const QString &name, const QString &origin,
                  const QString &category, const QString &description = QString());
void applyToIni(AppContext &ctx, QWidget *parent, const SensitivityProfile &p, const QString &label);
} // namespace profileactions

/// Everything known about a player, next to the user's own values.
class PlayerDetailDialog : public R6Dialog
{
    Q_OBJECT
public:
    /// exec() results besides Accepted / Rejected: the caller performs the edit / delete.
    enum Result { EditRequested = 2, DeleteRequested = 3 };
    PlayerDetailDialog(AppContext &ctx, const ProPlayer &player, QWidget *parent);
private:
    AppContext &m_ctx;
    ProPlayer m_player;
};

/// Side-by-side comparison of two configurations.
class CompareProfilesDialog : public R6Dialog
{
    Q_OBJECT
public:
    CompareProfilesDialog(const SensitivityProfile &mine, const QString &mineName, const SensitivityProfile &theirs,
                          const QString &theirName, QWidget *parent);
};

/// Add / edit a player with values the user types in.
class CommunityPlayerDialog : public R6Dialog
{
    Q_OBJECT
public:
    CommunityPlayerDialog(const ProPlayer &player, QWidget *parent);
    ProPlayer player() const;
private:
    ProPlayer m_player;
    QLineEdit *m_name;
    QLineEdit *m_description;
    ProfileForm *m_form;
};

} // namespace r6
