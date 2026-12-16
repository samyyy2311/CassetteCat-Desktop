#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QWindow>

#include <memory>

class PortalShortcuts;

struct HWND__;

class GlobalShortcutController final : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY shortcutsChanged)

  public:
    explicit GlobalShortcutController(QObject *parent = nullptr);
    ~GlobalShortcutController() override;

    bool supported() const;
    bool enabled() const;
    QString status() const;
    QVariantMap shortcuts() const;

    Q_INVOKABLE void setEnabled(bool enabled);
    Q_INVOKABLE bool setShortcut(const QString &action, const QString &shortcut);
    // Sets several at once, so two that swapped keys don't clash. One that can't be used gets its earlier key back if
    // that is still free.
    Q_INVOKABLE void setShortcuts(const QVariantMap &shortcuts);
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

    static bool selfCheck();

  signals:
    void enabledChanged();
    void statusChanged();
    void shortcutsChanged();
    void playPauseRequested();
    void nextRequested();
    void previousRequested();
    void favoriteRequested();
    void searchRequested();
    void miniPlayerRequested();
    void accessHintsRequested(bool visible);
    void accessKeyRequested(const QString &key);

  private:
    bool registerShortcuts();
#ifdef Q_OS_WIN
    bool registerOrRestore(const QString &action, const QString &previous);
#endif
    void unregisterShortcuts();
    void setStatus(const QString &status);
    bool trigger(int id);
    void setAccessHintsVisible(bool visible);

    bool m_enabled = false;
    bool m_altAlone = false;
    bool m_hintsShownByHold = false;
    bool m_accessHintsVisible = false;
    QTimer m_altHoldTimer;
    QString m_status;
    QVariantMap m_shortcuts;
    QSet<int> m_registeredIds;
#ifdef Q_OS_WIN
    HWND__ *hotkeyWindow();
    std::unique_ptr<QWindow> m_hotkeyWindow;
#endif
    PortalShortcuts *m_portal = nullptr;
};
