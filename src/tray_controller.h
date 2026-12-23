#pragma once

#include <QObject>
#include <QIcon>

class QAction;
class QMenu;
class QSystemTrayIcon;
class QUuid;

/// Links the Start menu shortcut to this app's notification clicks.
QUuid toastActivatorId();

class TrayController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

  public:
    explicit TrayController(const QIcon &icon, QObject *parent = nullptr);
    ~TrayController() override;

    bool available() const;

    Q_INVOKABLE void setTrack(const QString &title, const QString &artist);
    Q_INVOKABLE void setPlaying(bool playing);
    Q_INVOKABLE void notifyHidden();
    /// Called once hidden to the tray.
    /// The window's engine also drops what only the unloaded pages used.
    Q_INVOKABLE void releaseMemory(QObject *window);
    Q_INVOKABLE void showNotification(const QString &title, const QString &message);
    /// Silent, and replaces the last song's. Without a path to like, it has no Like button.
    Q_INVOKABLE void showNowPlaying(const QString &title, const QString &artist, const QString &album,
                                    const QString &cover, const QString &pathToLike);

  signals:
    void showRequested();
    void playPauseRequested();
    void nextRequested();
    void previousRequested();
    void quitRequested();
    void likeRequested(const QString &filePath);

  private:
    using Buttons = QList<std::pair<QString, QString>>;
    void notify(const QStringList &lines, const QString &coverFile = {}, const Buttons &buttons = {});

    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_menu = nullptr;
    QAction *m_playPauseAction = nullptr;
};
