#include "speakers.h"

#include "app_settings.h"
#include "local_http.h"
#include "self_check.h"
#include "streaming.h"

#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkDatagram>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QXmlStreamReader>

#include <algorithm>

namespace {

constexpr int kSearchMs = 10000;
constexpr quint16 kSsdpPort = 1900;
constexpr int kMaxRequestHead = 8192;
constexpr int kFailedPollsBeforeLost = 3;
constexpr int kFailedSongsBeforeStop = 3;
constexpr qint64 kStartTimeoutMs = 15000;
const QStringList kSpeakerFormats{"mp3", "flac", "m4a", "mp4", "aac", "ogg", "oga", "opus", "wav"};

// Renderers check these before they play a stream; without them some refuse it.
const QByteArray kDlnaHeaders = "transferMode.dlna.org: Streaming\r\n"
                                "contentFeatures.dlna.org: DLNA.ORG_OP=01;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n";

bool offline() {
    return SettingsController::globalValue("network/offlineBlackout", false).toBool();
}

QByteArray soapEnvelope(const QString &service, const QString &action, const QString &arguments) {
    return QStringLiteral(R"(<?xml version="1.0" encoding="utf-8"?>)"
                          R"(<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" )"
                          R"(s:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>)"
                          R"(<u:%1 xmlns:u="%2"><InstanceID>0</InstanceID>%3</u:%1></s:Body></s:Envelope>)")
        .arg(action, service, arguments)
        .toUtf8();
}

// The song's details as renderers with a screen show them.
QString didl(const QVariantMap &track, const QString &url, const QByteArray &contentType) {
    const auto text = [&](const char *key) { return track.value(key).toString().toHtmlEscaped(); };
    const QString title = track.value("title").toString().isEmpty() ? text("fileName") : text("title");
    return QStringLiteral(R"(<DIDL-Lite xmlns="urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/" )"
                          R"(xmlns:dc="http://purl.org/dc/elements/1.1/" )"
                          R"(xmlns:upnp="urn:schemas-upnp-org:metadata-1-0/upnp/">)"
                          R"(<item id="0" parentID="-1" restricted="1"><dc:title>%1</dc:title>)"
                          R"(<upnp:artist>%2</upnp:artist><upnp:album>%3</upnp:album>)"
                          R"(<upnp:class>object.item.audioItem.musicTrack</upnp:class>)"
                          R"(<res protocolInfo="http-get:*:%4:*">%5</res></item></DIDL-Lite>)")
        .arg(title, text("artist"), text("album"), QString::fromLatin1(contentType), url.toHtmlEscaped());
}

QString dlnaTime(qint64 ms) {
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600)
        .arg(seconds / 60 % 60, 2, 10, QChar('0'))
        .arg(seconds % 60, 2, 10, QChar('0'));
}

// "H:MM:SS", sometimes with fractions; -1 for NOT_IMPLEMENTED or anything else unreadable.
qint64 dlnaMs(const QString &time) {
    const QStringList parts = time.trimmed().split(':');
    if (parts.size() != 3)
        return -1;
    bool hoursOk = false;
    bool minutesOk = false;
    bool secondsOk = false;
    const qint64 hours = parts[0].toLongLong(&hoursOk);
    const qint64 minutes = parts[1].toLongLong(&minutesOk);
    const double seconds = parts[2].toDouble(&secondsOk);
    if (!hoursOk || !minutesOk || !secondsOk)
        return -1;
    return (hours * 3600 + minutes * 60) * 1000 + qint64(seconds * 1000);
}

QString soapValue(const QByteArray &xml, QStringView name) {
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        if (reader.readNext() == QXmlStreamReader::StartElement && reader.name() == name)
            return reader.readElementText();
    }
    return {};
}

// A media renderer's description, as {id, name, kind, avTransport, avService, rendering, renderingService}; empty
// for any other kind of device.
QVariantMap rendererFrom(const QByteArray &xml, const QUrl &location) {
    QXmlStreamReader reader(xml);
    QString name;
    QString udn;
    QUrl base = location;
    QString serviceType;
    QVariantMap renderer;
    bool isRenderer = false;
    while (!reader.atEnd()) {
        if (reader.readNext() != QXmlStreamReader::StartElement)
            continue;
        const QStringView tag = reader.name();
        if (tag == u"deviceType")
            isRenderer = isRenderer || reader.readElementText().contains(u"MediaRenderer");
        else if (tag == u"friendlyName" && name.isEmpty())
            name = reader.readElementText().trimmed();
        else if (tag == u"UDN" && udn.isEmpty())
            udn = reader.readElementText().trimmed();
        else if (tag == u"URLBase")
            base = QUrl(reader.readElementText().trimmed());
        else if (tag == u"serviceType")
            serviceType = reader.readElementText().trimmed();
        else if (tag == u"controlURL" && serviceType.startsWith(u"urn:schemas-upnp-org:service:AVTransport:"))
            renderer.insert({{"avTransport", reader.readElementText().trimmed()}, {"avService", serviceType}});
        else if (tag == u"controlURL" && serviceType.startsWith(u"urn:schemas-upnp-org:service:RenderingControl:"))
            renderer.insert({{"rendering", reader.readElementText().trimmed()}, {"renderingService", serviceType}});
    }
    if (!isRenderer || udn.isEmpty() || !renderer.contains("avTransport"))
        return {};
    for (const char *key : {"avTransport", "rendering"}) {
        if (renderer.contains(key))
            renderer.insert(key, base.resolved(QUrl(renderer.value(key).toString())));
    }
    renderer.insert({{"id", udn}, {"name", name.isEmpty() ? location.host() : name}, {"kind", "DLNA"}});
    return renderer;
}

} // namespace

SpeakerController::SpeakerController(StreamingController *streaming, QObject *parent)
    : QObject(parent), m_streaming(streaming), m_net(new QNetworkAccessManager(this)) {
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(kSearchMs);
    connect(&m_searchTimer, &QTimer::timeout, this, &SpeakerController::searchingChanged);
    connect(&m_discovery, &QUdpSocket::readyRead, this, &SpeakerController::readDiscovery);
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *socket = m_server.nextPendingConnection())
            serve(socket);
    });
    m_pollTimer.setInterval(1000);
    connect(&m_pollTimer, &QTimer::timeout, this, &SpeakerController::poll);
}

QVariantList SpeakerController::speakers() const {
    QVariantList list;
    for (const QVariantMap &speaker : m_found)
        list.append(QVariantMap{
            {"id", speaker.value("id")}, {"name", speaker.value("name")}, {"kind", speaker.value("kind")}});
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });
    return list;
}

void SpeakerController::search() {
    if (offline())
        return;
    if (m_discovery.state() != QAbstractSocket::BoundState)
        m_discovery.bind(QHostAddress::AnyIPv4, 0);
    const QVariantMap active = m_active;
    m_found.clear();
    if (!active.isEmpty())
        m_found.insert(active.value("id").toString(), active);
    m_described.clear();
    emit speakersChanged();
    const QByteArray request = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
                               "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    // Sent twice, as these datagrams can be lost.
    for (int i = 0; i < 2; ++i)
        m_discovery.writeDatagram(request, QHostAddress(QStringLiteral("239.255.255.250")), kSsdpPort);
    m_searchTimer.start();
    emit searchingChanged();
}

void SpeakerController::readDiscovery() {
    while (m_discovery.hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_discovery.receiveDatagram();
        if (!isLocalPeer(datagram.senderAddress()))
            continue;
        for (const QByteArray &line : datagram.data().split('\n')) {
            if (!line.toLower().startsWith("location:"))
                continue;
            const QUrl location(QString::fromLatin1(line.mid(9).trimmed()));
            // Only descriptions on the home network are read, so a reply can't send this computer elsewhere.
            if (location.scheme() == u"http" && isLocalPeer(QHostAddress(location.host())) &&
                !m_described.contains(location.toString())) {
                m_described.insert(location.toString());
                describe(location);
            }
        }
    }
}

void SpeakerController::describe(const QUrl &location) {
    QNetworkRequest request(location);
    request.setTransferTimeout(5000);
    QNetworkReply *reply = m_net->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, location] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QVariantMap renderer = rendererFrom(reply->read(256 * 1024), location);
        if (renderer.isEmpty() || m_found.contains(renderer.value("id").toString()))
            return;
        m_found.insert(renderer.value("id").toString(), renderer);
        emit speakersChanged();
    });
}

void SpeakerController::choose(const QString &id) {
    if (id == activeId() || (!id.isEmpty() && (!m_found.contains(id) || offline())))
        return;
    if (active())
        soap("av", "Stop", {});
    m_pollTimer.stop();
    m_active = id.isEmpty() ? QVariantMap() : m_found.value(id);
    m_failedPolls = 0;
    m_failedSongs = 0;
    m_served = {};
    if (active() && !m_server.isListening())
        m_server.listen(QHostAddress::AnyIPv4);
    else if (!active())
        m_server.close();
    emit activeChanged();
}

void SpeakerController::dropSpeaker(const QString &text) {
    emit message(text);
    m_pollTimer.stop();
    m_active.clear();
    m_served = {};
    m_server.close();
    emit lost(m_positionMs);
    emit activeChanged();
}

// Makes the song reachable for the speaker at an address only it is told. A server song goes through this computer,
// so the server's sign-in never leaves it.
QUrl SpeakerController::publish(const QVariantMap &track, const QUrl &source) {
    const QString ip = localIpv4();
    if (ip.isEmpty()) {
        emit message(tr("Connect this computer to Wi-Fi to play on %1").arg(activeName()));
        return {};
    }
    Served served;
    QString suffix;
    if (source.isLocalFile()) {
        suffix = QFileInfo(source.toLocalFile()).suffix().toLower();
        if (!kSpeakerFormats.contains(suffix)) {
            const QString title = track.value("title").toString();
            emit message(tr("Skipped %1: the speaker can't play this format")
                             .arg(title.isEmpty() ? track.value("fileName").toString() : title));
            return {};
        }
        served.filePath = source.toLocalFile();
        served.contentType = audioContentType(served.filePath);
    } else if (!track.value("remoteId").toString().isEmpty()) {
        suffix = track.value("format").toString().toLower();
        served.transcode = !kSpeakerFormats.contains(suffix);
        if (served.transcode)
            suffix = QStringLiteral("mp3");
        served.source = track.value("source").toString();
        served.remoteId = track.value("remoteId").toString();
        served.contentType = audioContentType("song." + suffix);
    } else {
        // Internet radio is public, so the speaker fetches it itself.
        return source;
    }
    served.token = QString::number(QRandomGenerator::system()->generate64(), 16) +
                   QString::number(QRandomGenerator::system()->generate64(), 16) + '.' + suffix;
    m_served = served;
    return QUrl(QStringLiteral("http://%1:%2/%3").arg(ip).arg(m_server.serverPort()).arg(served.token));
}

bool SpeakerController::load(const QVariantMap &track, const QUrl &source, qint64 startMs, bool play) {
    const QUrl url = publish(track, source);
    if (url.isEmpty())
        return false;
    m_trackUrl = url.toString();
    m_wantPlaying = play;
    m_seenPlaying = false;
    m_pendingSeekMs = startMs;
    m_positionMs = startMs;
    m_loadClock.start();
    const QString arguments = QStringLiteral("<CurrentURI>%1</CurrentURI><CurrentURIMetaData>%2</CurrentURIMetaData>")
                                  .arg(m_trackUrl.toHtmlEscaped(),
                                       didl(track, m_trackUrl, m_served.contentType).toHtmlEscaped());
    soap("av", "SetAVTransportURI", arguments, [this](bool ok, const QByteArray &) {
        if (ok && m_wantPlaying)
            soap("av", "Play", "<Speed>1</Speed>");
    });
    m_pollTimer.start();
    return true;
}

void SpeakerController::play() {
    m_wantPlaying = true;
    m_loadClock.start();
    soap("av", "Play", "<Speed>1</Speed>");
}

void SpeakerController::pause() {
    m_wantPlaying = false;
    soap("av", "Pause", {});
}

void SpeakerController::seek(qint64 positionMs) {
    m_positionMs = positionMs;
    // Most renderers only seek once a song is playing; until then the seek waits.
    if (!m_seenPlaying) {
        m_pendingSeekMs = positionMs;
        return;
    }
    soap("av", "Seek", "<Unit>REL_TIME</Unit><Target>" + dlnaTime(positionMs) + "</Target>");
}

void SpeakerController::setVolume(float volume) {
    if (m_active.contains("rendering"))
        soap("rendering", "SetVolume",
             "<Channel>Master</Channel><DesiredVolume>" + QString::number(qRound(volume * 100)) + "</DesiredVolume>");
}

void SpeakerController::soap(const QString &service, const QString &action, const QString &arguments,
                             std::function<void(bool, const QByteArray &)> answered) {
    if (!active())
        return;
    const QString serviceType = m_active.value(service == u"av" ? "avService" : "renderingService").toString();
    QNetworkRequest request(m_active.value(service == u"av" ? "avTransport" : "rendering").toUrl());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("text/xml; charset=\"utf-8\""));
    request.setRawHeader("SOAPACTION", ('"' + serviceType + '#' + action + '"').toUtf8());
    request.setTransferTimeout(4000);
    QNetworkReply *reply = m_net->post(request, soapEnvelope(serviceType, action, arguments));
    const QString speakerId = activeId();
    connect(reply, &QNetworkReply::finished, this, [this, reply, speakerId, answered] {
        reply->deleteLater();
        // An answer from a speaker no longer chosen changes nothing.
        if (answered && speakerId == activeId())
            answered(reply->error() == QNetworkReply::NoError, reply->readAll());
    });
}

void SpeakerController::poll() {
    soap("av", "GetPositionInfo", {}, [this](bool ok, const QByteArray &answer) {
        if (!ok) {
            if (++m_failedPolls >= kFailedPollsBeforeLost)
                dropSpeaker(tr("Lost connection to %1").arg(activeName()));
            return;
        }
        m_failedPolls = 0;
        const QString uri = soapValue(answer, u"TrackURI");
        if (m_seenPlaying && !uri.isEmpty() && !m_served.token.isEmpty() && !uri.contains(m_served.token)) {
            dropSpeaker(tr("%1 is playing something else now").arg(activeName()));
            return;
        }
        const qint64 position = dlnaMs(soapValue(answer, u"RelTime"));
        if (m_seenPlaying && position >= 0) {
            m_positionMs = position;
            emit positionChanged(position, std::max<qint64>(0, dlnaMs(soapValue(answer, u"TrackDuration"))));
        }
    });
    soap("av", "GetTransportInfo", {}, [this](bool ok, const QByteArray &answer) {
        if (!ok)
            return;
        const QString state = soapValue(answer, u"CurrentTransportState");
        if (state == u"PLAYING") {
            if (!m_seenPlaying) {
                m_seenPlaying = true;
                m_failedSongs = 0;
                if (m_pendingSeekMs > 0)
                    seek(std::exchange(m_pendingSeekMs, 0));
            }
            emit playingChanged(true);
        } else if (state == u"PAUSED_PLAYBACK") {
            emit playingChanged(false);
        } else if (state == u"STOPPED" || state == u"NO_MEDIA_PRESENT") {
            if (m_seenPlaying && m_wantPlaying) {
                m_seenPlaying = false;
                m_wantPlaying = false;
                emit ended();
            } else if (m_wantPlaying && m_loadClock.elapsed() > kStartTimeoutMs) {
                m_wantPlaying = false;
                if (++m_failedSongs >= kFailedSongsBeforeStop) {
                    dropSpeaker(tr("%1 couldn't play the last few songs").arg(activeName()));
                    return;
                }
                emit message(tr("%1 couldn't play this song, so it was skipped").arg(activeName()));
                emit ended();
            }
        }
    });
}

void SpeakerController::serve(QTcpSocket *socket) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    if (!isLocalPeer(socket->peerAddress())) {
        socket->abort();
        return;
    }
    QTimer::singleShot(5000, socket, [socket] {
        if (socket->property("answered").isNull())
            socket->abort();
    });
    connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
        if (!socket->property("answered").isNull())
            return;
        const QByteArray data = socket->peek(kMaxRequestHead);
        const qsizetype headEnd = data.indexOf("\r\n\r\n");
        if (headEnd < 0) {
            if (data.size() >= kMaxRequestHead)
                socket->abort();
            return;
        }
        socket->setProperty("answered", true);
        socket->read(headEnd + 4);
        const QList<QByteArray> lines = data.left(headEnd).split('\n');
        const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
        const QByteArray method = requestLine.value(0);
        QByteArray range;
        for (const QByteArray &line : lines.mid(1)) {
            if (line.toLower().startsWith("range:"))
                range = line.mid(6).trimmed();
        }
        if (m_served.token.isEmpty() || requestLine.value(1) != '/' + m_served.token.toLatin1() ||
            (method != "GET" && method != "HEAD")) {
            socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        if (method == "HEAD") {
            const QByteArray length =
                m_served.filePath.isEmpty()
                    ? QByteArray()
                    : "Content-Length: " + QByteArray::number(QFileInfo(m_served.filePath).size()) + "\r\n";
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: " + m_served.contentType + "\r\n" + length +
                          (m_served.transcode ? QByteArray() : QByteArray("Accept-Ranges: bytes\r\n")) + kDlnaHeaders +
                          "Connection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        if (!m_served.filePath.isEmpty())
            streamFile(socket, m_served.filePath, m_served.contentType, range, kDlnaHeaders);
        else
            proxy(socket, range);
    });
}

// Passes the server's answer on as it arrives, reading only as fast as the speaker takes it.
void SpeakerController::proxy(QTcpSocket *socket, const QByteArray &range) {
    QNetworkReply *reply = m_streaming->openForSpeaker(m_served.source, m_served.remoteId, m_served.transcode,
                                                       m_served.transcode ? QByteArray() : range);
    if (!reply) {
        socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->disconnectFromHost();
        return;
    }
    reply->setReadBufferSize(1024 * 1024);
    connect(socket, &QTcpSocket::disconnected, reply, &QNetworkReply::abort);
    const QByteArray contentType = m_served.contentType;
    const bool ranged = !m_served.transcode;
    auto headerSent = std::make_shared<bool>(false);
    const auto sendHeader = [socket, reply, contentType, ranged, headerSent] {
        if (*headerSent)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200 && status != 206)
            return;
        *headerSent = true;
        QByteArray header = "HTTP/1.1 " + QByteArray::number(status) +
                            (status == 206 ? " Partial Content\r\n" : " OK\r\n") + "Content-Type: " + contentType +
                            "\r\n";
        for (const QByteArray &name : {QByteArray("Content-Length"), QByteArray("Content-Range")}) {
            if (reply->hasRawHeader(name))
                header += name + ": " + reply->rawHeader(name) + "\r\n";
        }
        if (ranged)
            header += "Accept-Ranges: bytes\r\n";
        socket->write(header + kDlnaHeaders + "Connection: close\r\n\r\n");
    };
    const auto pump = [socket, reply, sendHeader, headerSent] {
        sendHeader();
        while (*headerSent && reply->bytesAvailable() > 0 && socket->bytesToWrite() < 512 * 1024)
            socket->write(reply->read(64 * 1024));
    };
    connect(reply, &QNetworkReply::readyRead, socket, pump);
    connect(socket, &QTcpSocket::bytesWritten, reply, pump);
    connect(reply, &QNetworkReply::finished, socket, [socket, reply, pump, headerSent] {
        pump();
        if (!*headerSent)
            socket->write("HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        else
            socket->write(reply->readAll());
        socket->disconnectFromHost();
    });
}

bool SpeakerController::selfCheck() {
    SelfCheck check("Speakers");
    check.expect(dlnaTime(3'723'000) == "1:02:03", "writes a DLNA time");
    check.expect(dlnaMs("1:02:03.500") == 3'723'500, "reads a DLNA time");
    check.expect(dlnaMs("NOT_IMPLEMENTED") == -1, "ignores a time the speaker doesn't give");
    const QByteArray description = R"(<root><URLBase>http://192.168.1.9:1400/</URLBase><device>
        <deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType><friendlyName>Kitchen</friendlyName>
        <UDN>uuid:abc</UDN><serviceList>
        <service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType>
        <controlURL>/rc/control</controlURL></service>
        <service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType>
        <controlURL>/av/control</controlURL></service></serviceList></device></root>)";
    const QVariantMap renderer = rendererFrom(description, QUrl("http://192.168.1.9:1400/desc.xml"));
    check.expect(renderer.value("name") == "Kitchen" && renderer.value("id") == "uuid:abc", "reads a speaker's name");
    check.expect(renderer.value("avTransport").toUrl() == QUrl("http://192.168.1.9:1400/av/control") &&
                     renderer.value("rendering").toUrl() == QUrl("http://192.168.1.9:1400/rc/control"),
                 "finds where to send playback and volume");
    check.expect(rendererFrom(QByteArray(description).replace("MediaRenderer", "MediaServer"), {}).isEmpty(),
                 "leaves out devices that can't play");
    const QString metadata = didl({{"title", "A & B"}, {"artist", "<C>"}}, "http://x/1.mp3", "audio/mpeg");
    check.expect(metadata.contains("A &amp; B") && metadata.contains("&lt;C&gt;") && metadata.contains("audio/mpeg"),
                 "escapes the song's details");
    check.expect(soapValue(R"(<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body>)"
                           R"(<u:R xmlns:u="urn:x"><RelTime>0:00:05</RelTime></u:R></s:Body></s:Envelope>)",
                           u"RelTime") == "0:00:05",
                 "reads a speaker's answer");
    return check.passed();
}
