#include "stream_relay.h"

#include "local_http.h"
#include "remote_tls.h"
#include "self_check.h"

#include <QDataStream>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QMediaPlayer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslConfiguration>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <atomic>

StreamRelay::StreamRelay(std::function<void(QNetworkReply *, const QList<QSslError> &)> onSslErrors)
    : m_onSslErrors(std::move(onSslErrors)), m_server(new QTcpServer), m_net(new QNetworkAccessManager(m_server)) {
    // The player would send even this computer's own address through a proxy set this way.
    if (qEnvironmentVariableIsSet("http_proxy"))
        qputenv("no_proxy", qgetenv("no_proxy") + ",127.0.0.1");
    QObject::connect(m_server, &QTcpServer::newConnection, m_server, [this] {
        while (QTcpSocket *socket = m_server->nextPendingConnection())
            serve(socket);
    });
    m_server->moveToThread(&m_thread);
    QObject::connect(&m_thread, &QThread::finished, m_server, &QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(
        m_server,
        [this] {
            if (m_server->listen(QHostAddress::LocalHost))
                m_port = m_server->serverPort();
            else
                qWarning().noquote() << "[STREAMING] relay not started:" << m_server->errorString();
        },
        Qt::BlockingQueuedConnection);
}

StreamRelay::~StreamRelay() {
    m_thread.quit();
    m_thread.wait();
}

QUrl StreamRelay::addressFor(const QString &player, const QUrl &source) {
    if (m_port == 0)
        return {};
    const QByteArray path = '/' + QUuid::createUuid().toByteArray(QUuid::Id128);
    const QMutexLocker locker(&m_mutex);
    m_songs.insert(player, {path, source});
    return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_port).arg(QString::fromLatin1(path)));
}

QUrl StreamRelay::sourceFor(const QByteArray &path) {
    const QMutexLocker locker(&m_mutex);
    for (const Song &song : std::as_const(m_songs)) {
        if (song.path == path)
            return song.source;
    }
    return {};
}

void StreamRelay::serve(QTcpSocket *socket) {
    QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    onRequest(socket, [this, socket](const QByteArray &method, const QByteArray &path, const QByteArray &range) {
        const QUrl source = sourceFor(path);
        if (source.isEmpty() || method != "GET") {
            socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        QNetworkRequest request(source);
        // Compressed data would no longer match the length and ranges passed on.
        request.setRawHeader("Accept-Encoding", "identity");
        if (!range.isEmpty())
            request.setRawHeader("Range", range);
        QNetworkReply *reply = m_net->get(request);
        QObject::connect(reply, &QNetworkReply::sslErrors, reply,
                         [this, reply](const QList<QSslError> &errors) { m_onSslErrors(reply, errors); });
        QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
        relayReply(socket, reply, {"Content-Type", "Content-Length", "Content-Range", "Accept-Ranges"});
    });
}

bool StreamRelay::selfCheck() {
    SelfCheck check("Stream relay");
    const QTemporaryDir dir;
    const QString songPath = dir.filePath("song.wav");
    // Four seconds of 8 kHz mono silence.
    constexpr quint32 bytes = 64000;
    QFile song(songPath);
    if (!song.open(QIODevice::WriteOnly)) {
        check.expect(false, "writes a test song");
        return check.passed();
    }
    QDataStream out(&song);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + bytes);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << bytes;
    out.writeRawData(QByteArray(bytes, '\0').constData(), bytes);
    song.close();

    // A music server with a certificate no system trusts.
    QSslServer server;
    server.setSslConfiguration(remoteTlsConfiguration());
    server.listen(QHostAddress::LocalHost);
    QByteArrayList asked;
    QObject::connect(&server, &QTcpServer::pendingConnectionAvailable, &server, [&] {
        while (QTcpSocket *socket = server.nextPendingConnection()) {
            onRequest(socket, [&, socket](const QByteArray &, const QByteArray &path, const QByteArray &range) {
                asked.append(path);
                streamFile(socket, songPath, "audio/wav", range);
            });
        }
    });
    const QUrl source(QStringLiteral("https://127.0.0.1:%1/stream?key=s3cret").arg(server.serverPort()));

    std::atomic_bool trusted = false;
    StreamRelay relay([&](QNetworkReply *reply, const QList<QSslError> &) {
        if (trusted)
            reply->ignoreSslErrors();
    });
    QNetworkAccessManager net;
    struct Answer {
        int status;
        QByteArray body;
    };
    const auto get = [&](const QUrl &url, const QByteArray &range = {}) {
        QNetworkRequest request(url);
        request.setTransferTimeout(10000);
        if (!range.isEmpty())
            request.setRawHeader("Range", range);
        QNetworkReply *reply = net.get(request);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        reply->deleteLater();
        return Answer{reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll()};
    };

    const QUrl first = relay.addressFor("player", source);
    check.expect(first.host() == "127.0.0.1" && !first.toString().contains("s3cret"),
                 "gives the player an address without the sign-in");
    check.expect(get(first).status == 502 && asked.isEmpty(), "sends nothing to a server whose certificate is refused");
    trusted = true;
    check.expect(song.open(QIODevice::ReadOnly), "reads the test song");
    const QByteArray whole = song.readAll();
    const Answer all = get(first);
    check.expect(all.status == 200 && all.body == whole && asked.value(0) == "/stream?key=s3cret",
                 "passes a song on whole");
    const Answer part = get(first, "bytes=40-59");
    check.expect(part.status == 206 && part.body == whole.mid(40, 20), "passes on a part, for skipping");
    check.expect(get(QUrl(first.toString() + "0")).status == 404, "answers no other address");
    const QUrl preview = relay.addressFor("preview", source);
    check.expect(get(first).status == 200 && get(preview).status == 200, "keeps each player's song");
    const QUrl next = relay.addressFor("player", source);
    check.expect(get(first).status == 404 && get(next).status == 200, "drops a song once the player has the next");

    QMediaPlayer player;
    const auto waitFor = [&](const std::function<bool()> &done) {
        for (const QDeadlineTimer deadline(10000); !done() && !deadline.hasExpired();) {
            QEventLoop loop;
            QTimer::singleShot(20, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return done();
    };
    player.setSource(next);
    check.expect(waitFor([&] { return player.mediaStatus() == QMediaPlayer::LoadedMedia; }) &&
                     player.duration() == 4000 && player.isSeekable(),
                 "lets the player open a song and skip in it");
    return check.passed();
}
