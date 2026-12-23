#pragma once

#include <QImage>
#include <QObject>
#include <QRecursiveMutex>
#include <QSet>
#include <QSettings>
#include <QUrl>
#include <QVariant>

class SettingsController final : public QObject {
    Q_OBJECT

  public:
    explicit SettingsController(QObject *parent = nullptr);
    ~SettingsController() override;

    /// The largest backup the app reads, and so the largest it writes.
    static constexpr qint64 kMaxBackupBytes = 64 * 1024 * 1024;

    static SettingsController *instance();
    static QVariant globalValue(const QString &key, const QVariant &defaultValue = QVariant());
    static void setGlobalValue(const QString &key, const QVariant &value);
    static QVariantMap globalGroup(const QString &group);
    static void removeGlobal(const QString &key);
    /// Kept out of settings.ini, which is rewritten whole on each change. Moved from \p legacyKey on first read.
    static QString loadDataFile(const QString &name, const QString &legacyKey);
    static bool saveDataFile(const QString &name, const QString &text, const QString &legacyKey);
    static bool selfCheck();

    Q_INVOKABLE void setValue(const QString &key, const QVariant &value);
    Q_INVOKABLE void setValues(const QVariantMap &values);
    Q_INVOKABLE QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const;
    Q_INVOKABLE void sync();
    Q_INVOKABLE QString loadData(const QString &name, const QString &legacyKey) const;
    Q_INVOKABLE bool saveData(const QString &name, const QString &text, const QString &legacyKey);

    Q_INVOKABLE bool exportTextFile(const QUrl &url, const QString &text);
    /// Empty when over \p maxBytes or unreadable, so a large wrong file can't stall the app.
    Q_INVOKABLE QString readTextFile(const QUrl &url, qint64 maxBytes = kMaxBackupBytes) const;
    /// Replaces the automatic backup in \p folder, keeping the one before as an older copy.
    /// Empty when saved, "missing" when the folder isn't there, else "failed".
    Q_INVOKABLE QString saveAutoBackup(const QUrl &folder, const QString &text);
    Q_INVOKABLE bool hasAutoBackup(const QUrl &folder) const;
    Q_INVOKABLE bool saveImage(const QUrl &url, const QImage &image);
    Q_INVOKABLE void copyToClipboard(const QString &text);
    Q_INVOKABLE bool copyImageToClipboard(const QImage &image);
    Q_INVOKABLE void showInFolder(const QString &filePath);
    Q_INVOKABLE bool systemAnimations() const;
    Q_INVOKABLE QString getLogFilePath() const;
    Q_INVOKABLE QString readRecentLogs(int maxLines = 150) const;
    Q_INVOKABLE void clearLogs();
    Q_INVOKABLE void openLogFile();
    /// {code, name}, each named in its own language.
    Q_INVOKABLE QVariantList languages() const;
    /// Empty follows the system.
    Q_INVOKABLE void setLanguage(const QString &code);

  signals:
    void languageChanged();

  private:
    static inline SettingsController *s_instance = nullptr;
    static inline QSet<QString> s_unreadData;
    mutable QRecursiveMutex m_mutex;
    mutable QSettings m_settings;
};
