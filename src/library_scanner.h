#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

/// What a scan writes on its error output before the path of each file it opens, so a crash can be put down to one;
/// without a path, none is open.
inline constexpr const char *kScanReading = "reading:";

/// \p skipped are files that crashed an earlier scan.
QVariantList scanTracks(const QString &folder, const QStringList &skipped = {});
bool scanSelfCheck();
