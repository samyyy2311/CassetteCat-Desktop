#pragma once

#include <QObject>
#include <QString>

// Credential Manager on Windows, Secret Service on Linux. Never in QSettings, never returned to QML.
class CredentialVault final : public QObject {
    Q_OBJECT

  public:
    using QObject::QObject;

    Q_INVOKABLE bool saveSecret(const QString &key, const QString &secret);
    Q_INVOKABLE QString loadSecret(const QString &key) const;
    Q_INVOKABLE bool clearSecret(const QString &key);

    /// True when the last read failed because the keyring was unreachable.
    static bool unavailable();
    static QString redactSecrets(const QString &text);
};
