#pragma once

#include "core/presets/PresetStore.h"
#include "core/sensitivity/SensitivityProfile.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <optional>

/// Pure helpers for the online features (no network, no UI): server address policy, PKCE,
/// and conversion of presets to and from the platform's JSON with the same limits the server
/// enforces. Data coming back from the server is checked again here: nothing is trusted because
/// of where it came from.
namespace r6::online {

/// Accepts "https://host[:port]" (any host) or "http://localhost|127.0.0.1|[::1][:port]" (local
/// development only). No user info, path, query or fragment. Returns the normalised origin.
std::optional<QUrl> normalizeServerUrl(const QString &text, QString *error = nullptr);
/// Same policy, for addresses the server tells us about (e.g. the website to open in a browser).
bool isAllowedWebUrl(const QUrl &url);

/// Cryptographically random bytes from the operating system, base64url without padding.
QString randomToken(int bytes);
/// RFC 7636 S256: base64url(SHA-256(verifier)).
QString pkceChallenge(const QString &verifier);

/// Removes values outside the ranges the server accepts. Returns the names of removed fields.
QStringList sanitizeProfile(SensitivityProfile &p);
/// True if the profile has at least one in-game sensitivity value (the server requires one).
bool hasAnySensitivity(const SensitivityProfile &p);

/// Library sync: a local preset as the server stores it (name + payload), and back.
bool isValidClientId(const QString &id);
QString libraryName(const Preset &p);
QJsonObject libraryPayload(const Preset &p);
/// Fingerprint of what sync transfers (name, description, category, tags, favourite, settings);
/// last-used dates and similar local-only fields do not count as changes.
QByteArray syncHash(const Preset &p);
std::optional<Preset> presetFromLibrary(const QString &clientId, const QString &name, const QJsonObject &payload);

/// Community posts: tags as the server accepts them (lowercase letters, digits, dashes; max 8).
QStringList postTags(const QStringList &tags);

} // namespace r6::online
