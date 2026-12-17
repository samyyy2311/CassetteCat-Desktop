#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTcpServer>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class CastSession;
class QNetworkAccessManager;
class QNetworkReply;
class QTcpSocket;
class StreamingController;

/// The queue stays in the app; the player hands songs here and hears back position and end.
class SpeakerController final : public QObject {
    Q_OBJECT
    /// {id, name, kind}; kind is "DLNA" or "Chromecast".
    Q_PROPERTY(QVariantList speakers READ speakers NOTIFY speakersChanged)
    Q_PROPERTY(QString activeId READ activeId NOTIFY activeChanged)
    Q_PROPERTY(QString activeName READ activeName NOTIFY activeChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)

  public:
    explicit SpeakerController(StreamingController *streaming, QObject *parent = nullptr);
    static bool selfCheck();

    QVariantList speakers() const;
    QString activeId() const {
        return m_active.value("id").toString();
    }
    QString activeName() const {
        return m_active.value("name").toString();
    }
    bool searching() const {
        return m_searchTimer.isActive();
    }
    bool active() const {
        return !m_active.isEmpty();
    }

    Q_INVOKABLE void search();
    /// Empty returns to this computer.
    Q_INVOKABLE void choose(const QString &id);
    /// Waits briefly for a DLNA Stop before exit.
    void leaveBeforeQuit();

    /// False when it can't play, after saying why.
    bool load(const QVariantMap &track, const QUrl &source, qint64 startMs, bool play);
    void play();
    void pause();
    void seek(qint64 positionMs);
    void setVolume(float volume);

  signals:
    void speakersChanged();
    void activeChanged();
    void searchingChanged();
    void message(const QString &text);
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void playingChanged(bool playing);
    void ended();
    /// Skip rather than repeat.
    void songRefused();
    /// Playback returns here, paused, at \p positionMs.
    void lost(qint64 positionMs);

  private:
    struct Served {
        QString token;
        QString filePath;
        QString source;
        QString remoteId;
        bool transcode = false;
        QByteArray contentType;
        QString coverToken;
        QString coverPath;
    };

    void readDiscovery();
    void readCastDiscovery();
    void castStatus(const QString &state, const QString &idleReason, qint64 positionMs, qint64 durationMs);
    void songFailed();
    void checkStartLater();
    void describe(const QUrl &location);
    void serve(QTcpSocket *socket);
    void closeMediaConnections();
    void proxy(QTcpSocket *socket, const QByteArray &range);
    QUrl publish(const QVariantMap &track, const QUrl &source);
    void soap(const QString &service, const QString &action, const QString &arguments,
              std::function<void(bool, const QByteArray &)> answered = {});
    void poll();
    void dropSpeaker(const QString &text);

    StreamingController *m_streaming;
    QNetworkAccessManager *m_net;
    QUdpSocket m_discovery;
    QUdpSocket m_castDiscovery;
    CastSession *m_cast = nullptr;
    QString m_coverUrl;
    QTimer m_searchTimer;
    QHash<QString, QVariantMap> m_found;
    QSet<QString> m_described;
    // The rest are dropped when the search ends.
    QSet<QString> m_seen;
    QVariantMap m_active;
    QTcpServer m_server;
    Served m_served;
    QTimer m_pollTimer;
    QString m_trackUrl;
    bool m_wantPlaying = false;
    bool m_seenPlaying = false;
    // So Play skips rather than waits.
    bool m_loadRefused = false;
    // Since the last Play; m_seenPlaying covers the whole song.
    bool m_playConfirmed = false;
    // So a state read before Play or Pause can't undo it.
    quint64 m_commandRevision = 0;
    // So a slow reply can't undo a newer one.
    quint64 m_transportPolls = 0;
    quint64 m_transportApplied = 0;
    int m_failedTransportPolls = 0;
    // DLNA speakers report the old song until they take the new URL.
    bool m_uriSet = false;
    qint64 m_pendingSeekMs = 0;
    qint64 m_positionMs = 0;
    int m_failedPolls = 0;
    int m_failedSongs = 0;
    QElapsedTimer m_loadClock;
    // So answers for earlier choices are ignored.
    quint64 m_generation = 0;
};
