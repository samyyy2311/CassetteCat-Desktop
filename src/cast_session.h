#pragma once

#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

/// Length-prefixed protobuf carrying JSON over TLS on port 8009.
class CastSession final : public QObject {
    Q_OBJECT

  public:
    CastSession(const QHostAddress &host, quint16 port, QObject *parent = nullptr);
    static bool selfCheck();

    /// \p details is {title, artist, album, image}; image must be fetchable by the Chromecast.
    void load(const QUrl &url, const QByteArray &contentType, const QVariantMap &details, qint64 startMs, bool play);
    void play();
    void pause();
    void seek(qint64 positionMs);
    void setVolume(float volume);
    void stop();

  signals:
    /// PLAYING, PAUSED, BUFFERING or IDLE; idleReason FINISHED, ERROR, CANCELLED or INTERRUPTED.
    void status(const QString &playerState, const QString &idleReason, qint64 positionMs, qint64 durationMs);
    /// The connection ended, or another app took over the Chromecast.
    void closed(bool takenOver);

  private:
    void send(const QString &destination, const QString &nameSpace, QJsonObject payload);
    void readMessages();
    void receive(const QString &source, const QString &nameSpace, const QJsonObject &payload);
    void media(QJsonObject payload);
    void close(bool takenOver);

    QSslSocket m_socket;
    QByteArray m_buffer;
    QTimer m_heartbeat;
    QTimer m_statusTimer;
    QElapsedTimer m_lastHeard;
    int m_requestId = 0;
    int m_loadRequestId = 0;
    QString m_transportId;
    QString m_sessionId;
    int m_mediaSessionId = 0;
    double m_volume = -1;
    QJsonObject m_pendingLoad;
    // Requested before the song loaded.
    QString m_queuedCommand;
    qint64 m_queuedSeekMs = -1;
    bool m_closed = false;
};
