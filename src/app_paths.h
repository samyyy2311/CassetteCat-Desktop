#pragma once

#include <QString>

QString settingsFilePath();
QString debugLogFilePath();
QString logFilePath();
QString libraryCacheFilePath();
/// The dated log of counted plays that the yearly recap reads.
QString listeningLogFilePath();
/// The newest backup the paired phone sent.
QString phoneBackupFilePath();
