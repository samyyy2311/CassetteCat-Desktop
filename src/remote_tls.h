#pragma once

#include <QSslConfiguration>

/// Made on first use and pinned by phones. Null when it can't be loaded or made.
QSslConfiguration remoteTlsConfiguration();
