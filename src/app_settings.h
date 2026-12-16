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

    static SettingsController *instance();
    static QVariant globalValue(const QString &key, const QVariant &defaultValue = QVariant());
    static void setGlobalValue(const QString &key, const QVariant &value);
    static QVariantMap globalGroup(const QString &group);
    static void removeGlobal(const QString &key);
    /// Larger data kept in its own file, since settings.ini is rewritten whole on every change. The first time it's
    /// read, it moves over from \p legacyKey in settings.ini. Data that can't be read isn't saved over until the next
    /// launch.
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
    /// Empty for a file over \p maxBytes or one that can't be read, so picking a large unrelated file can't stall
    /// the app.
    Q_INVOKABLE QString readTextFile(const QUrl &url, qint64 maxBytes = 64 * 1024 * 1024) const;
    Q_INVOKABLE bool saveImage(const QUrl &url, const QImage &image);
    Q_INVOKABLE void copyToClipboard(const QString &text);
    Q_INVOKABLE bool copyImageToClipboard(const QImage &image);
    Q_INVOKABLE void showInFolder(const QString &filePath);
    Q_INVOKABLE bool systemAnimations() const;
    Q_INVOKABLE QString getLogFilePath() const;
    Q_INVOKABLE QString readRecentLogs(int maxLines = 150) const;
    Q_INVOKABLE void clearLogs();
    Q_INVOKABLE void openLogFile();
    /// The languages there are translations for, as {code, name}, each named in its own language.
    Q_INVOKABLE QVariantList languages() const;
    /// Saves the interface language, a code from languages() or empty to follow the system, and switches to it.
    Q_INVOKABLE void setLanguage(const QString &code);

  signals:
    void languageChanged();

  private:
    static inline SettingsController *s_instance = nullptr;
    static inline QSet<QString> s_unreadData;
    mutable QRecursiveMutex m_mutex;
    mutable QSettings m_settings;
};
