#pragma once

#include <QHash>
#include <QMutex>
#include <QSslError>
#include <QThread>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;
class QTcpSocket;

/// Fetches server songs for the media player, which doesn't check certificates itself. The player is given an address
/// on this computer that only it knows, so it never sees the server's sign-in either.
class StreamRelay {
  public:
    /// \p onSslErrors decides about a certificate the system doesn't trust; it's called on the relay's own thread.
    explicit StreamRelay(std::function<void(QNetworkReply *, const QList<QSslError> &)> onSslErrors);
    ~StreamRelay();
    StreamRelay(const StreamRelay &) = delete;
    StreamRelay &operator=(const StreamRelay &) = delete;

    /// Where \p player can read \p source. Each player has one song at a time, so its last address stops working.
    QUrl addressFor(const QString &player, const QUrl &source);

    static bool selfCheck();

  private:
    void serve(QTcpSocket *socket);
    QUrl sourceFor(const QByteArray &path);

    struct Song {
        QByteArray path;
        QUrl source;
    };

    std::function<void(QNetworkReply *, const QList<QSslError> &)> m_onSslErrors;
    // The player waits for data while it opens or stops a song, so the window's thread can't be the one to bring it.
    QThread m_thread;
    QTcpServer *m_server;
    QNetworkAccessManager *m_net;
    quint16 m_port = 0;
    QMutex m_mutex;
    QHash<QString, Song> m_songs;
};
