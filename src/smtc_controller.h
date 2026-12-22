#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

class PlayerController;

class SmtcController final : public QObject {
    Q_OBJECT

  public:
    explicit SmtcController(PlayerController *player, QObject *parent = nullptr);
    ~SmtcController() override;

    void initialize(quintptr hwnd);
    void updateTrack(const QString &title, const QString &artist, const QString &album, const QString &artworkPath);
    void updatePlaybackStatus(bool isPlaying);
    void updateTimeline(qint64 positionMs, qint64 durationMs);
    /// A saved cover for a song with none of its own, such as a server song; empty while it downloads.
    void setCoverLookup(std::function<QString(const QString &filePath)> lookup);
    /// Shows a cover that arrived after the song started.
    void refreshCover();

  signals:
    void playRequested();
    void pauseRequested();
    void nextRequested();
    void previousRequested();
    void seekRequested(qint64 positionMs);

  private slots:
    void onTrackChanged();
    void onPlayingChanged();
    void onPositionChanged();

  private:
    void togglePlayback();
    class Private;
    Private *d = nullptr;
    PlayerController *m_player = nullptr;
    std::function<QString(const QString &)> m_coverLookup;
    bool m_coverMissing = false;
    qint64 m_timelinePosition = 0;
    QElapsedTimer m_timelineAge;
};
