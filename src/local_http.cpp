#include "local_http.h"

#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QTcpSocket>
#include <QUdpSocket>

#include <memory>

namespace {
struct ByteRange {
    qint64 start;
    qint64 end;
    bool partial;
};

// A single range only: "bytes=start-", "bytes=start-end", or "bytes=-length" for the end of the file. A range that
// can't be read is ignored and the whole file sent, as HTTP asks.
ByteRange byteRange(const QByteArray &range, qint64 size) {
    ByteRange result{0, size - 1, range.startsWith("bytes=") && !range.contains(',')};
    if (!result.partial)
        return result;
    const QList<QByteArray> bounds = range.mid(6).split('-');
    bool startOk = false;
    bool endOk = false;
    const qint64 first = bounds.value(0).trimmed().toLongLong(&startOk);
    const qint64 last = bounds.value(1).trimmed().toLongLong(&endOk);
    if (bounds.size() != 2) {
        result.partial = false;
    } else if (bounds.value(0).trimmed().isEmpty() && endOk && last > 0) {
        result.start = qMax<qint64>(0, size - last);
    } else if (startOk && (endOk || bounds.value(1).trimmed().isEmpty())) {
        result.start = first;
        if (endOk)
            result.end = qMin(result.end, last);
    } else {
        result.partial = false;
    }
    return result;
}

} // namespace

QByteArray audioContentType(const QString &path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "mp3")
        return "audio/mpeg";
    if (suffix == "flac")
        return "audio/flac";
    if (suffix == "m4a" || suffix == "mp4" || suffix == "alac")
        return "audio/mp4";
    if (suffix == "aac")
        return "audio/aac";
    if (suffix == "ogg" || suffix == "oga" || suffix == "opus")
        return "audio/ogg";
    if (suffix == "wav")
        return "audio/wav";
    return "application/octet-stream";
}

bool isLocalPeer(const QHostAddress &peer) {
    bool isV4 = false;
    const QHostAddress address(peer.toIPv4Address(&isV4));
    const QHostAddress &checked = isV4 ? address : peer;
    return checked.isLoopback() || checked.isPrivateUse() || checked.isLinkLocal();
}

QString localIpv4(const QHostAddress &peer) {
    // The adapter holding the default route is the one on the home network; a hotspot or VM adapter can also have a
    // 192.168 address. Connecting a UDP socket only picks the route and sends nothing.
    QUdpSocket route;
    route.connectToHost(peer.isNull() ? QHostAddress(QStringLiteral("192.0.2.1")) : peer, 9);
    if (route.waitForConnected(100) && route.localAddress().isPrivateUse())
        return route.localAddress().toString();

    QString fallback;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        const auto flags = interface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) || interface.type() == QNetworkInterface::Virtual)
            continue;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || !ip.isPrivateUse())
                continue;
            // Home routers hand out 192.168.x; 172.x is usually a VM or WSL adapter.
            if (ip.toString().startsWith("192.168."))
                return ip.toString();
            if (fallback.isEmpty())
                fallback = ip.toString();
        }
    }
    return fallback;
}

void streamFile(QTcpSocket *socket, const QString &path, const QByteArray &contentType, const QByteArray &range,
                const QByteArray &extraHeaders) {
    auto *file = new QFile(path, socket);
    if (!file->open(QIODevice::ReadOnly)) {
        socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->disconnectFromHost();
        return;
    }
    const qint64 size = file->size();
    auto [start, end, partial] = byteRange(range, size);
    // An empty file has no byte to start at, so it is sent whole rather than refused.
    if (size == 0)
        start = 0, partial = false;
    if (partial && (start < 0 || start > end || start >= size)) {
        socket->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + QByteArray::number(size) +
                      "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->disconnectFromHost();
        return;
    }
    file->seek(start);
    QByteArray header = partial ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(start) +
                                      '-' + QByteArray::number(end) + '/' + QByteArray::number(size) + "\r\n"
                                : QByteArray("HTTP/1.1 200 OK\r\n");
    header += "Content-Type: " + contentType + "\r\nContent-Length: " + QByteArray::number(end - start + 1) +
              "\r\nAccept-Ranges: bytes\r\n" + extraHeaders + "Connection: close\r\n\r\n";
    socket->write(header);
    // Sent in chunks as the socket drains, so a long song never sits in memory at once.
    auto remaining = std::make_shared<qint64>(end - start + 1);
    const auto pump = [socket, file, remaining] {
        while (*remaining > 0 && socket->bytesToWrite() < 256 * 1024) {
            const QByteArray chunk = file->read(qMin<qint64>(64 * 1024, *remaining));
            // A failed read sends nothing more, so the listener is told the song ended rather than left waiting.
            if (chunk.isEmpty()) {
                socket->disconnectFromHost();
                return;
            }
            *remaining -= chunk.size();
            if (socket->write(chunk) < 0) {
                socket->disconnectFromHost();
                return;
            }
        }
        if (*remaining <= 0 || file->atEnd())
            socket->disconnectFromHost();
    };
    QObject::connect(socket, &QTcpSocket::bytesWritten, socket, pump);
    pump();
}
