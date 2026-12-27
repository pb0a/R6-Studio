#pragma once

#include <QByteArray>
#include <QString>

namespace r6::fileutil {

constexpr qint64 kMaxConfigSize = 4 * 1024 * 1024; ///< GameSettings.ini is a few KB; refuse anything absurd.

QString sha256Hex(const QByteArray &data);

/// Reads a whole file. Fails with a readable message if missing, unreadable or larger than maxSize.
bool readAll(const QString &path, QByteArray *out, QString *error, qint64 maxSize = kMaxConfigSize);

/// Writes via QSaveFile: data goes to a temporary file in the same folder and is
/// renamed over the target only once fully written, so the target is never left half-written.
bool writeAtomic(const QString &path, const QByteArray &data, QString *error);

/// State of Windows Security's "Controlled folder access" (ransomware protection), which blocks
/// apps that are not allowed from changing files in protected folders such as Documents.
enum class ControlledFolderAccess { Off, Block, Audit, Unknown };
ControlledFolderAccess controlledFolderAccess();

/// Checks, without changing the file, that Windows will let this process replace it: the file
/// can be opened for writing and replacing, and a temporary file can be created next to it
/// (that is how files are written). On failure `explanation` says what is blocking the write.
/// `ignoreReadOnly`: the read-only attribute will be cleared by the caller, so do not report it.
bool checkWritable(const QString &path, QString *explanation, bool ignoreReadOnly = false);

/// Plain-language explanation of a failed write for a Windows error code (access denied,
/// file in use, disk full...). Exposed for tests; `cfa` normally comes from controlledFolderAccess().
QString explainWriteError(const QString &path, unsigned long windowsError, ControlledFolderAccess cfa);

bool isReadOnly(const QString &path);
/// True for cloud placeholders (e.g. OneDrive "online-only" files) whose content is not on disk.
bool isCloudPlaceholder(const QString &path);
bool setReadOnly(const QString &path, bool readOnly);

/// Absolute, cleaned path with native separators normalised; used as a comparison key.
QString normalizedPath(const QString &path);
bool samePath(const QString &a, const QString &b);
/// True if `child` is inside (or equal to) `parent`.
bool isWithin(const QString &child, const QString &parent);

QString humanSize(qint64 bytes);
QString sanitizeFileName(QString name);

} // namespace r6::fileutil
