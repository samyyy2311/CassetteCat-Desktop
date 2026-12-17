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

/// The player doesn't check certificates. It gets a private local URL, so it never sees the sign-in.
class StreamRelay {
  public:
    /// \p onSslErrors runs on the relay's own thread.
    explicit StreamRelay(std::function<void(QNetworkReply *, const QList<QSslError> &)> onSslErrors);
    ~StreamRelay();
    StreamRelay(const StreamRelay &) = delete;
    StreamRelay &operator=(const StreamRelay &) = delete;

    /// One song per player, so its last address stops working.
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
    // The player blocks on data while opening or stopping, so the UI thread can't supply it.
    QThread m_thread;
    QTcpServer *m_server;
    QNetworkAccessManager *m_net;
    quint16 m_port = 0;
    QMutex m_mutex;
    QHash<QString, Song> m_songs;
};
