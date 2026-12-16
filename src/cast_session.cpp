#include "cast_session.h"

#include "self_check.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtEndian>

namespace {

const QString kReceiver = QStringLiteral("receiver-0");
const QString kSender = QStringLiteral("sender-0");
const QString kConnection = QStringLiteral("urn:x-cast:com.google.cast.tp.connection");
const QString kHeartbeat = QStringLiteral("urn:x-cast:com.google.cast.tp.heartbeat");
const QString kReceiverNamespace = QStringLiteral("urn:x-cast:com.google.cast.receiver");
const QString kMedia = QStringLiteral("urn:x-cast:com.google.cast.media");
// The standard media receiver every Chromecast has.
const QString kMediaReceiverApp = QStringLiteral("CC1A5196");
constexpr quint32 kMaxMessageBytes = 64 * 1024;
constexpr int kSilentMsBeforeLost = 15000;

void appendVarint(QByteArray &out, quint64 value) {
    while (value >= 0x80) {
        out.append(char((value & 0x7f) | 0x80));
        value >>= 7;
    }
    out.append(char(value));
}

void appendField(QByteArray &out, int number, const QByteArray &bytes) {
    appendVarint(out, quint64(number) << 3 | 2);
    appendVarint(out, quint64(bytes.size()));
    out += bytes;
}

// A CastMessage: protocol version and payload type are always 0, meaning version 1.0 and a UTF-8 payload.
QByteArray castFrame(const QString &source, const QString &destination, const QString &nameSpace,
                     const QByteArray &payload) {
    QByteArray message("\x08\x00", 2);
    appendField(message, 2, source.toUtf8());
    appendField(message, 3, destination.toUtf8());
    appendField(message, 4, nameSpace.toUtf8());
    message.append("\x28\x00", 2);
    appendField(message, 6, payload);
    QByteArray frame(4, '\0');
    qToBigEndian<quint32>(quint32(message.size()), frame.data());
    return frame + message;
}

struct CastMessage {
    QString source;
    QString nameSpace;
    QByteArray payload;
    bool ok = false;
};

bool readVarint(const QByteArray &data, qsizetype &at, quint64 &value) {
    value = 0;
    for (int shift = 0; shift < 64 && at < data.size(); shift += 7) {
        const auto byte = quint8(data[at++]);
        value |= quint64(byte & 0x7f) << shift;
        if (!(byte & 0x80))
            return true;
    }
    return false;
}

CastMessage parseMessage(const QByteArray &data) {
    CastMessage message;
    qsizetype at = 0;
    while (at < data.size()) {
        quint64 key = 0;
        quint64 value = 0;
        if (!readVarint(data, at, key))
            return {};
        const int wireType = int(key & 7);
        if (wireType == 0) {
            if (!readVarint(data, at, value))
                return {};
            continue;
        }
        if (wireType != 2 || !readVarint(data, at, value) || value > quint64(data.size() - at))
            return {};
        const QByteArray bytes = data.mid(at, qsizetype(value));
        at += qsizetype(value);
        if (key >> 3 == 2)
            message.source = QString::fromUtf8(bytes);
        else if (key >> 3 == 4)
            message.nameSpace = QString::fromUtf8(bytes);
        else if (key >> 3 == 6)
            message.payload = bytes;
    }
    message.ok = true;
    return message;
}

} // namespace

CastSession::CastSession(const QHostAddress &host, quint16 port, QObject *parent) : QObject(parent) {
    // A Chromecast's certificate is signed for the device by its maker, not for an address, so it can't be checked
    // the way a website's is; the connection is still encrypted.
    m_socket.setPeerVerifyMode(QSslSocket::VerifyNone);
    connect(&m_socket, &QSslSocket::encrypted, this, [this] {
        m_lastHeard.start();
        send(kReceiver, kConnection, {{"type", "CONNECT"}});
        send(kReceiver, kReceiverNamespace, {{"type", "LAUNCH"}, {"appId", kMediaReceiverApp}});
        if (m_volume >= 0)
            setVolume(float(m_volume));
        m_heartbeat.start();
    });
    connect(&m_socket, &QSslSocket::readyRead, this, &CastSession::readMessages);
    connect(&m_socket, &QSslSocket::disconnected, this, [this] { close(false); });
    connect(&m_socket, &QSslSocket::errorOccurred, this, [this] { close(false); });
    m_heartbeat.setInterval(5000);
    connect(&m_heartbeat, &QTimer::timeout, this, [this] {
        if (m_lastHeard.elapsed() > kSilentMsBeforeLost) {
            close(false);
            return;
        }
        send(kReceiver, kHeartbeat, {{"type", "PING"}});
    });
    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, [this] {
        if (!m_transportId.isEmpty())
            send(m_transportId, kMedia, {{"type", "GET_STATUS"}});
    });
    m_socket.connectToHostEncrypted(host.toString(), port);
    QTimer::singleShot(kSilentMsBeforeLost, this, [this] {
        if (!m_socket.isEncrypted())
            close(false);
    });
}

void CastSession::send(const QString &destination, const QString &nameSpace, QJsonObject payload) {
    if (nameSpace != kConnection && nameSpace != kHeartbeat)
        payload.insert("requestId", ++m_requestId);
    // A failure reply for a song already replaced by a newer one is ignored.
    if (payload.value("type").toString() == u"LOAD")
        m_loadRequestId = m_requestId;
    m_socket.write(castFrame(kSender, destination, nameSpace, QJsonDocument(payload).toJson(QJsonDocument::Compact)));
}

void CastSession::readMessages() {
    m_buffer += m_socket.readAll();
    while (m_buffer.size() >= 4) {
        const quint32 length = qFromBigEndian<quint32>(m_buffer.constData());
        if (length > kMaxMessageBytes) {
            close(false);
            return;
        }
        if (m_buffer.size() < qsizetype(4 + length))
            return;
        const CastMessage message = parseMessage(m_buffer.mid(4, length));
        m_buffer.remove(0, 4 + length);
        // Only a message that reads as one shows the receiver is still there.
        const QJsonDocument payload = message.ok ? QJsonDocument::fromJson(message.payload) : QJsonDocument();
        if (!payload.isObject())
            continue;
        m_lastHeard.start();
        receive(message.source, message.nameSpace, payload.object());
    }
}

void CastSession::receive(const QString &source, const QString &nameSpace, const QJsonObject &payload) {
    const QString type = payload.value("type").toString();
    if (nameSpace == kHeartbeat && type == u"PING") {
        send(source, kHeartbeat, {{"type", "PONG"}});
    } else if (nameSpace == kConnection && type == u"CLOSE" && source == m_transportId) {
        close(true);
    } else if (nameSpace == kReceiverNamespace && type == u"RECEIVER_STATUS") {
        QJsonObject app;
        const QJsonArray applications = payload.value("status").toObject().value("applications").toArray();
        for (const QJsonValue &value : applications) {
            if (value.toObject().value("appId").toString() == kMediaReceiverApp) {
                app = value.toObject();
                break;
            }
        }
        if (m_sessionId.isEmpty() && !app.isEmpty()) {
            m_sessionId = app.value("sessionId").toString();
            m_transportId = app.value("transportId").toString();
            send(m_transportId, kConnection, {{"type", "CONNECT"}});
            if (!m_pendingLoad.isEmpty())
                send(m_transportId, kMedia, std::exchange(m_pendingLoad, {}));
            m_statusTimer.start();
        } else if (!m_sessionId.isEmpty() && app.value("sessionId").toString() != m_sessionId) {
            // With no media app left the session just ended; another one means someone else took the speaker.
            close(!applications.isEmpty());
        }
    } else if (nameSpace == kMedia && type == u"MEDIA_STATUS") {
        media(payload);
    } else if (nameSpace == kMedia && (type == u"LOAD_FAILED" || type == u"LOAD_CANCELLED") &&
               payload.value("requestId").toInt() == m_loadRequestId) {
        emit status("IDLE", "ERROR", 0, 0);
    }
}

void CastSession::media(QJsonObject payload) {
    const QJsonArray statuses = payload.value("status").toArray();
    if (statuses.isEmpty())
        return;
    const QJsonObject current = statuses.first().toObject();
    const int mediaSessionId = current.value("mediaSessionId").toInt();
    // Statuses for earlier songs can still be in flight, so a song's session is taken only from the receiver's answer
    // to its LOAD, and after that only its own statuses count.
    if (m_mediaSessionId == 0) {
        if (m_loadRequestId == 0 || payload.value("requestId").toInt() != m_loadRequestId || mediaSessionId == 0)
            return;
        m_mediaSessionId = mediaSessionId;
        // Asked for before the song had loaded.
        if (!m_queuedCommand.isEmpty())
            send(m_transportId, kMedia,
                 {{"type", std::exchange(m_queuedCommand, {})}, {"mediaSessionId", m_mediaSessionId}});
        if (m_queuedSeekMs >= 0)
            seek(std::exchange(m_queuedSeekMs, -1));
    } else if (mediaSessionId != 0 && mediaSessionId != m_mediaSessionId) {
        return;
    }
    emit status(current.value("playerState").toString(), current.value("idleReason").toString(),
                qint64(current.value("currentTime").toDouble() * 1000),
                qint64(current.value("media").toObject().value("duration").toDouble() * 1000));
}

void CastSession::load(const QUrl &url, const QByteArray &contentType, const QVariantMap &details, qint64 startMs,
                       bool play) {
    QJsonObject metadata{{"metadataType", 3},
                         {"title", details.value("title").toString()},
                         {"artist", details.value("artist").toString()},
                         {"albumName", details.value("album").toString()}};
    if (!details.value("image").toString().isEmpty())
        metadata.insert("images", QJsonArray{QJsonObject{{"url", details.value("image").toString()}}});
    const QJsonObject request{{"type", "LOAD"},
                              {"media", QJsonObject{{"contentId", url.toString()},
                                                    {"contentType", QString::fromLatin1(contentType)},
                                                    {"streamType", "BUFFERED"},
                                                    {"metadata", metadata}}},
                              {"autoplay", play},
                              {"currentTime", double(startMs) / 1000}};
    m_mediaSessionId = 0;
    m_loadRequestId = 0;
    m_queuedCommand.clear();
    m_queuedSeekMs = -1;
    if (m_transportId.isEmpty())
        m_pendingLoad = request;
    else
        send(m_transportId, kMedia, request);
}

void CastSession::play() {
    if (m_mediaSessionId == 0) {
        m_queuedCommand = QStringLiteral("PLAY");
        // A LOAD not sent yet starts the way the last press asked.
        if (!m_pendingLoad.isEmpty())
            m_pendingLoad.insert("autoplay", true);
        return;
    }
    send(m_transportId, kMedia, {{"type", "PLAY"}, {"mediaSessionId", m_mediaSessionId}});
}

void CastSession::pause() {
    if (m_mediaSessionId == 0) {
        m_queuedCommand = QStringLiteral("PAUSE");
        if (!m_pendingLoad.isEmpty())
            m_pendingLoad.insert("autoplay", false);
        return;
    }
    send(m_transportId, kMedia, {{"type", "PAUSE"}, {"mediaSessionId", m_mediaSessionId}});
}

void CastSession::seek(qint64 positionMs) {
    if (m_mediaSessionId == 0) {
        if (!m_pendingLoad.isEmpty())
            m_pendingLoad.insert("currentTime", double(std::max<qint64>(0, positionMs)) / 1000);
        else
            m_queuedSeekMs = std::max<qint64>(0, positionMs);
        return;
    }
    send(m_transportId, kMedia,
         {{"type", "SEEK"}, {"mediaSessionId", m_mediaSessionId}, {"currentTime", double(positionMs) / 1000}});
}

void CastSession::setVolume(float volume) {
    m_volume = volume;
    if (!m_socket.isEncrypted())
        return;
    send(kReceiver, kReceiverNamespace, {{"type", "SET_VOLUME"}, {"volume", QJsonObject{{"level", double(volume)}}}});
}

// Leaves the Chromecast idle again, as choosing another output means it should stop playing.
void CastSession::stop() {
    if (!m_sessionId.isEmpty())
        send(kReceiver, kReceiverNamespace, {{"type", "STOP"}, {"sessionId", m_sessionId}});
    m_socket.flush();
    m_closed = true;
    m_heartbeat.stop();
    m_statusTimer.stop();
    m_socket.disconnectFromHost();
}

void CastSession::close(bool takenOver) {
    if (m_closed)
        return;
    m_closed = true;
    m_heartbeat.stop();
    m_statusTimer.stop();
    m_socket.abort();
    emit closed(takenOver);
}

bool CastSession::selfCheck() {
    SelfCheck check("Chromecast");
    const QByteArray frame = castFrame(kSender, kReceiver, kHeartbeat, R"({"type":"PING"})");
    check.expect(qFromBigEndian<quint32>(frame.constData()) == quint32(frame.size() - 4),
                 "prefixes each message's length");
    const CastMessage message = parseMessage(frame.mid(4));
    check.expect(message.ok && message.source == kSender && message.nameSpace == kHeartbeat &&
                     message.payload == R"({"type":"PING"})",
                 "reads back the message it writes");
    check.expect(!parseMessage(QByteArray("\x12\x7f", 2)).ok, "rejects a field longer than the message");
    const QByteArray longText(300, 'a');
    check.expect(parseMessage(castFrame(longText, kReceiver, kMedia, "{}").mid(4)).source == longText,
                 "reads lengths that take more than one byte");

    CastSession cast(QHostAddress::LocalHost, 9);
    const auto statusFor = [](int id) {
        return QJsonObject{{"status", QJsonArray{QJsonObject{{"mediaSessionId", id}, {"playerState", "PLAYING"}}}}};
    };
    const auto answer = [&](int id, int requestId) {
        QJsonObject status = statusFor(id);
        status.insert("requestId", requestId);
        return status;
    };
    int statuses = 0;
    QObject::connect(&cast, &CastSession::status, [&statuses] { ++statuses; });
    cast.m_mediaSessionId = 5;
    cast.load(QUrl("http://192.168.1.2/a"), "audio/mpeg", {}, 0, true);
    cast.m_loadRequestId = 7;
    cast.media(statusFor(5));
    cast.media(answer(6, 3));
    check.expect(cast.m_mediaSessionId == 0 && statuses == 0, "ignores statuses that don't answer the song's LOAD");
    cast.media(answer(8, 7));
    check.expect(cast.m_mediaSessionId == 8 && statuses == 1, "takes the session from the answer to its LOAD");
    cast.media(statusFor(6));
    check.expect(cast.m_mediaSessionId == 8 && statuses == 1, "passes on nothing from an earlier song's session");
    return check.passed();
}
