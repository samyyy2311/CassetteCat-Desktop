#pragma once

#include <QObject>
#include <QString>

// Windows keeps secrets in Credential Manager and Linux in Secret Service, through libsecret.
// They never go into QSettings, and stored ones are never handed back to QML.
class CredentialVault final : public QObject {
    Q_OBJECT

  public:
    using QObject::QObject;

    Q_INVOKABLE bool saveSecret(const QString &key, const QString &secret);
    Q_INVOKABLE QString loadSecret(const QString &key) const;
    Q_INVOKABLE bool clearSecret(const QString &key);

    /// Whether the last read failed because the system's keyring couldn't be reached.
    static bool unavailable();
    static QString redactSecrets(const QString &text);
};
