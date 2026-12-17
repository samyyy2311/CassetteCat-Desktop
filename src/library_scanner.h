#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

/// Written before each opened path, so a crash can be blamed on a file.
inline constexpr const char *kScanReading = "reading:";

/// \p skipped crashed an earlier scan.
QVariantList scanTracks(const QString &folder, const QStringList &skipped = {});
bool scanSelfCheck();
