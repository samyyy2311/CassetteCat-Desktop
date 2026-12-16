#include "speakers.h"

#include "app_settings.h"
#include "cast_session.h"
#include "local_http.h"
#include "self_check.h"
#include "streaming.h"

#include <QEventLoop>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkDatagram>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpSocket>
#include <QUuid>
#include <QXmlStreamReader>
#include <QtEndian>

#include <algorithm>

namespace {

constexpr int kSearchMs = 10000;
constexpr quint16 kSsdpPort = 1900;
constexpr quint16 kMdnsPort = 5353;
constexpr int kMaxRequestHead = 8192;
constexpr int kFailedPollsBeforeLost = 3;
constexpr int kFailedSongsBeforeStop = 3;
constexpr qint64 kStartTimeoutMs = 15000;
const QStringList kSpeakerFormats{"mp3", "flac", "m4a", "mp4", "aac", "ogg", "oga", "opus", "wav"};

// Renderers check these before they play a stream; without them some refuse it.
const QByteArray kDlnaHeaders =
    "transferMode.dlna.org: Streaming\r\n"
    "contentFeatures.dlna.org: DLNA.ORG_OP=01;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n";

bool offline() {
    return SettingsController::globalValue("network/offlineBlackout", false).toBool();
}

QByteArray soapEnvelope(const QString &service, const QString &action, const QString &arguments) {
    return QStringLiteral(R"(<?xml version="1.0" encoding="utf-8"?>)"
                          R"(<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" )"
                          R"(s:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>)"
                          R"(<u:%1 xmlns:u="%2"><InstanceID>0</InstanceID>%3</u:%1></s:Body></s:Envelope>)")
        .arg(action, service.toHtmlEscaped(), arguments)
        .toUtf8();
}

// The song's details as renderers with a screen show them.
QString didl(const QVariantMap &track, const QString &url, const QByteArray &contentType, const QString &coverUrl) {
    const auto text = [&](const char *key) { return track.value(key).toString().toHtmlEscaped(); };
    const QString title = track.value("title").toString().isEmpty() ? text("fileName") : text("title");
    return QStringLiteral(R"(<DIDL-Lite xmlns="urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/" )"
                          R"(xmlns:dc="http://purl.org/dc/elements/1.1/" )"
                          R"(xmlns:upnp="urn:schemas-upnp-org:metadata-1-0/upnp/">)"
                          R"(<item id="0" parentID="-1" restricted="1"><dc:title>%1</dc:title>)"
                          R"(<upnp:artist>%2</upnp:artist><upnp:album>%3</upnp:album>)"
                          R"(<upnp:class>object.item.audioItem.musicTrack</upnp:class>%6)"
                          R"(<res protocolInfo="http-get:*:%4:*">%5</res></item></DIDL-Lite>)")
        .arg(title, text("artist"), text("album"), QString::fromLatin1(contentType), url.toHtmlEscaped(),
             coverUrl.isEmpty() ? QString() : "<upnp:albumArtURI>" + coverUrl.toHtmlEscaped() + "</upnp:albumArtURI>");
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
    // The bounds also leave out "nan" and lengths too large to count.
    if (!hoursOk || !minutesOk || !secondsOk || hours < 0 || hours > 9999 || minutes < 0 || minutes > 59 ||
        !(seconds >= 0 && seconds < 60))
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
        if (!renderer.contains(key))
            continue;
        const QUrl control = base.resolved(QUrl(renderer.value(key).toString()));
        // Playback requests carry the song's address, so they only go to the device that answered discovery.
        if (control.host() != location.host() || control.scheme() != u"http")
            return {};
        renderer.insert(key, control);
    }
    renderer.insert({{"id", udn}, {"name", name.isEmpty() ? location.host() : name}, {"kind", "DLNA"}});
    return renderer;
}

// Asks for Chromecasts, with the bit that asks for answers straight back to this socket.
QByteArray castQuery() {
    QByteArray packet("\0\0\0\0\0\x01\0\0\0\0\0\0", 12);
    for (const QByteArray &label : {QByteArray("_googlecast"), QByteArray("_tcp"), QByteArray("local")})
        packet += char(label.size()) + label;
    packet.append("\0\0\x0c\x80\x01", 5);
    return packet;
}

// A DNS name, following the pointers that shorten repeated names; empty when the packet is malformed.
QString readName(const QByteArray &data, qsizetype &at) {
    QStringList labels;
    qsizetype resumeAt = -1;
    int jumps = 0;
    while (at < data.size()) {
        const auto length = quint8(data[at]);
        if (length == 0) {
            ++at;
            if (resumeAt >= 0)
                at = resumeAt;
            return labels.join('.');
        }
        if ((length & 0xc0) == 0xc0) {
            if (at + 1 >= data.size() || ++jumps > 16)
                return {};
            if (resumeAt < 0)
                resumeAt = at + 2;
            at = (length & 0x3f) << 8 | quint8(data[at + 1]);
            continue;
        }
        labels.append(QString::fromUtf8(data.mid(at + 1, length)));
        at += 1 + length;
    }
    return {};
}

// Chromecasts in an mDNS answer, as {id, name, kind, host, port}. A device's address comes from the answer when it
// gives one, as a speaker group is announced by one of its members.
QList<QVariantMap> castDevicesFrom(const QByteArray &data, const QHostAddress &sender) {
    if (data.size() < 12)
        return {};
    const auto word = [&](qsizetype at) { return qFromBigEndian<quint16>(data.constData() + at); };
    qsizetype at = 12;
    for (int i = 0; i < word(4); ++i) {
        readName(data, at);
        at += 4;
    }
    QHash<QString, QVariantMap> instances;
    QHash<QString, QHostAddress> addresses;
    const int records = word(6) + word(8) + word(10);
    for (int i = 0; i < records && at < data.size(); ++i) {
        const QString name = readName(data, at);
        if (name.isEmpty() || at + 10 > data.size())
            break;
        const quint16 type = word(at);
        const quint16 length = word(at + 8);
        at += 10;
        if (at + length > data.size())
            break;
        if (type == 33 && length > 6 && name.endsWith(u"._googlecast._tcp.local")) {
            qsizetype target = at + 6;
            instances[name].insert({{"port", word(at + 4)}, {"target", readName(data, target)}});
        } else if (type == 16 && name.endsWith(u"._googlecast._tcp.local")) {
            for (qsizetype entry = at; entry < at + length; entry += 1 + quint8(data[entry])) {
                const QString text = QString::fromUtf8(data.mid(entry + 1, quint8(data[entry])));
                if (text.startsWith(u"fn=") || text.startsWith(u"id="))
                    instances[name].insert(text.left(2), text.mid(3));
            }
        } else if (type == 1 && length == 4) {
            addresses.insert(name, QHostAddress(qFromBigEndian<quint32>(data.constData() + at)));
        }
        at += length;
    }
    QList<QVariantMap> devices;
    for (auto it = instances.cbegin(); it != instances.cend(); ++it) {
        if (!it->contains("port"))
            continue;
        const QString id = it->value("id").toString();
        const QString name = it->value("fn").toString();
        devices.append({{"id", "cast:" + (id.isEmpty() ? it.key() : id)},
                        {"name", name.isEmpty() ? it.key().section('.', 0, 0) : name},
                        {"kind", "Chromecast"},
                        {"host", addresses.value(it->value("target").toString(), sender).toString()},
                        {"port", it->value("port")}});
    }
    return devices;
}

} // namespace

SpeakerController::SpeakerController(StreamingController *streaming, QObject *parent)
    : QObject(parent), m_streaming(streaming), m_net(new QNetworkAccessManager(this)) {
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(kSearchMs);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] {
        const qsizetype before = m_found.size();
        m_found.removeIf([this](QHash<QString, QVariantMap>::iterator it) {
            return !m_seen.contains(it.key()) && it.key() != activeId();
        });
        if (m_found.size() != before)
            emit speakersChanged();
        emit searchingChanged();
    });
    connect(&m_discovery, &QUdpSocket::readyRead, this, &SpeakerController::readDiscovery);
    connect(&m_castDiscovery, &QUdpSocket::readyRead, this, &SpeakerController::readCastDiscovery);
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
        list.append(
            QVariantMap{{"id", speaker.value("id")}, {"name", speaker.value("name")}, {"kind", speaker.value("kind")}});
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
    m_described.clear();
    m_seen.clear();
    const QByteArray request =
        "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
        "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    if (m_castDiscovery.state() != QAbstractSocket::BoundState)
        m_castDiscovery.bind(QHostAddress::AnyIPv4, 0);
    // Sent twice, as these datagrams can be lost.
    for (int i = 0; i < 2; ++i) {
        m_discovery.writeDatagram(request, QHostAddress(QStringLiteral("239.255.255.250")), kSsdpPort);
        m_castDiscovery.writeDatagram(castQuery(), QHostAddress(QStringLiteral("224.0.0.251")), kMdnsPort);
    }
    m_searchTimer.start();
    emit searchingChanged();
}

void SpeakerController::readDiscovery() {
    while (m_discovery.hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_discovery.receiveDatagram();
        if (offline() || !isLocalPeer(datagram.senderAddress()))
            continue;
        for (const QByteArray &line : datagram.data().split('\n')) {
            if (!line.toLower().startsWith("location:") || m_described.size() >= 64)
                continue;
            const QUrl location(QString::fromLatin1(line.mid(9).trimmed()));
            // Only a description on the device that answered is read, so a reply can't send this computer elsewhere.
            if (location.scheme() == u"http" &&
                QHostAddress(location.host()).isEqual(datagram.senderAddress(), QHostAddress::ConvertV4MappedToIPv4) &&
                !m_described.contains(location.toString())) {
                m_described.insert(location.toString());
                describe(location);
            }
        }
    }
}

void SpeakerController::readCastDiscovery() {
    while (m_castDiscovery.hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_castDiscovery.receiveDatagram();
        if (offline() || !isLocalPeer(datagram.senderAddress()))
            continue;
        for (const QVariantMap &device : castDevicesFrom(datagram.data(), datagram.senderAddress())) {
            if (!isLocalPeer(QHostAddress(device.value("host").toString())))
                continue;
            m_seen.insert(device.value("id").toString());
            // A speaker already listed is updated too, as its address can change.
            if (m_found.value(device.value("id").toString()) != device) {
                m_found.insert(device.value("id").toString(), device);
                emit speakersChanged();
            }
        }
    }
}

namespace {
constexpr qint64 maxReplyBytes = 256 * 1024;
}

void SpeakerController::describe(const QUrl &location) {
    QNetworkRequest request(location);
    request.setTransferTimeout(5000);
    // Not followed, so a redirect can't lead off the device that answered discovery.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = m_net->get(request);
    // A longer answer stalls here until it times out.
    reply->setReadBufferSize(maxReplyBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, location] {
        reply->deleteLater();
        // A failed read is tried again at the device's next answer in this search.
        if (offline() || reply->error() != QNetworkReply::NoError) {
            m_described.remove(location.toString());
            return;
        }
        const QVariantMap renderer = rendererFrom(reply->readAll(), location);
        if (renderer.isEmpty())
            return;
        m_seen.insert(renderer.value("id").toString());
        if (m_found.value(renderer.value("id").toString()) == renderer)
            return;
        m_found.insert(renderer.value("id").toString(), renderer);
        emit speakersChanged();
    });
}

void SpeakerController::choose(const QString &id) {
    if (id == activeId() || (!id.isEmpty() && (!m_found.contains(id) || offline())))
        return;
    // Checked before leaving the current output, so a speaker that can't be served leaves playback where it is.
    if (!id.isEmpty() && !m_server.isListening() && !m_server.listen(QHostAddress::AnyIPv4)) {
        emit message(tr("Couldn't start sharing songs with %1").arg(m_found.value(id).value("name").toString()));
        return;
    }
    if (m_cast) {
        m_cast->disconnect(this);
        m_cast->stop();
        m_cast->deleteLater();
        m_cast = nullptr;
    } else if (active()) {
        soap("av", "Stop", {});
    }
    m_pollTimer.stop();
    ++m_generation;
    m_active = id.isEmpty() ? QVariantMap() : m_found.value(id);
    if (m_active.value("kind").toString() == u"Chromecast") {
        m_cast = new CastSession(QHostAddress(m_active.value("host").toString()),
                                 quint16(m_active.value("port").toUInt()), this);
        connect(m_cast, &CastSession::status, this, &SpeakerController::castStatus);
        connect(m_cast, &CastSession::closed, this, [this](bool takenOver) {
            dropSpeaker(takenOver ? tr("%1 is playing something else now").arg(activeName())
                                  : tr("Lost connection to %1").arg(activeName()));
        });
    }
    m_failedPolls = 0;
    m_failedTransportPolls = 0;
    m_failedSongs = 0;
    m_served = {};
    closeMediaConnections();
    if (!active())
        m_server.close();
    emit activeChanged();
}

// The event loop no longer runs once the app is quitting, so the Stop request would otherwise never be sent.
void SpeakerController::leaveBeforeQuit() {
    if (active() && !m_cast) {
        QEventLoop loop;
        soap("av", "Stop", {}, [&loop](bool, const QByteArray &) { loop.quit(); });
        QTimer::singleShot(1500, &loop, &QEventLoop::quit);
        loop.exec();
    }
    // Moves the generation on, so the Stop's answer can't reach the loop once it's gone.
    choose("");
}

void SpeakerController::dropSpeaker(const QString &text) {
    emit message(text);
    m_pollTimer.stop();
    ++m_generation;
    if (m_cast) {
        m_cast->disconnect(this);
        m_cast->deleteLater();
        m_cast = nullptr;
    }
    m_active.clear();
    m_served = {};
    m_server.close();
    closeMediaConnections();
    emit lost(m_positionMs);
    emit activeChanged();
}

// Makes the song reachable for the speaker at an address only it is told. A server song goes through this computer,
// so the server's sign-in never leaves it.
QUrl SpeakerController::publish(const QVariantMap &track, const QUrl &source) {
    const QString speakerHost =
        m_cast ? m_active.value("host").toString() : m_active.value("avTransport").toUrl().host();
    const QString ip = localIpv4(QHostAddress(speakerHost));
    if (ip.isEmpty()) {
        dropSpeaker(tr("Connect this computer to Wi-Fi to play on %1").arg(activeName()));
        return {};
    }
    Served served;
    QString suffix;
    // A downloaded server song in a format the speaker can't take goes through the server, which converts it.
    const bool serverSong = !track.value("remoteId").toString().isEmpty();
    if (source.isLocalFile() &&
        (!serverSong || kSpeakerFormats.contains(QFileInfo(source.toLocalFile()).suffix().toLower()))) {
        suffix = QFileInfo(source.toLocalFile()).suffix().toLower();
        if (!kSpeakerFormats.contains(suffix)) {
            if (++m_failedSongs >= kFailedSongsBeforeStop) {
                dropSpeaker(tr("%1 couldn't play the last few songs").arg(activeName()));
                return {};
            }
            const QString title = track.value("title").toString();
            emit message(tr("Skipped %1: the speaker can't play this format")
                             .arg(title.isEmpty() ? track.value("fileName").toString() : title));
            return {};
        }
        served.filePath = source.toLocalFile();
        served.contentType = audioContentType(served.filePath);
    } else if (serverSong) {
        suffix = track.value("format").toString().toLower();
        // A chosen stream quality is kept on a speaker too, which means converting to MP3 as for this computer.
        served.transcode = !kSpeakerFormats.contains(suffix) || m_streaming->streamLimitKbps() > 0;
        if (served.transcode)
            suffix = QStringLiteral("mp3");
        served.source = track.value("source").toString();
        served.remoteId = track.value("remoteId").toString();
        served.contentType = audioContentType("song." + suffix);
    } else {
        // Internet radio is public, so the speaker fetches it itself.
        m_served = {};
        m_coverUrl.clear();
        return source;
    }
    const QString stem = QUuid::createUuid().toString(QUuid::Id128);
    served.token = stem + '.' + suffix;
    const QString base = QStringLiteral("http://%1:%2/").arg(ip).arg(m_server.serverPort());
    const QUrl cover(track.value("artworkUrl").toString());
    if (cover.isLocalFile() && QFileInfo::exists(cover.toLocalFile())) {
        served.coverPath = cover.toLocalFile();
        served.coverToken = stem + "-cover." + QFileInfo(served.coverPath).suffix().toLower();
    }
    // Replaced only once the new song is accepted, so a skipped one leaves the playing song reachable.
    m_coverUrl = served.coverToken.isEmpty() ? QString() : base + served.coverToken;
    m_served = served;
    return QUrl(base + served.token);
}

bool SpeakerController::load(const QVariantMap &track, const QUrl &source, qint64 startMs, bool play) {
    // Set first, so a speaker dropped while loading hands this song back at its own start.
    m_positionMs = startMs;
    const QUrl url = publish(track, source);
    if (url.isEmpty()) {
        // The speaker still holds the last song, so Play mustn't resume it under this one's name. It can still be
        // paused, which the caller does.
        ++m_generation;
        m_loadRefused = true;
        m_wantPlaying = false;
        return false;
    }
    m_trackUrl = url.toString();
    m_wantPlaying = play;
    m_seenPlaying = false;
    m_loadRefused = false;
    m_uriSet = false;
    m_playConfirmed = false;
    m_pendingSeekMs = startMs;
    m_positionMs = startMs;
    m_loadClock.start();
    ++m_generation;
    if (play)
        checkStartLater();
    if (m_cast) {
        m_cast->load(
            url, m_served.contentType.isEmpty() ? QByteArrayLiteral("audio/mpeg") : m_served.contentType,
            {{"title", track.value("title").toString().isEmpty() ? track.value("fileName") : track.value("title")},
             {"artist", track.value("artist")},
             {"album", track.value("album")},
             {"image", m_coverUrl}},
            startMs, play);
        return true;
    }
    const QString arguments =
        QStringLiteral("<CurrentURI>%1</CurrentURI><CurrentURIMetaData>%2</CurrentURIMetaData>")
            .arg(m_trackUrl.toHtmlEscaped(), didl(track, m_trackUrl, m_served.contentType, m_coverUrl).toHtmlEscaped());
    soap("av", "SetAVTransportURI", arguments, [this](bool ok, const QByteArray &) {
        m_uriSet = ok;
        if (!ok && m_wantPlaying)
            songFailed();
        else if (!ok)
            m_loadRefused = true;
        else if (m_wantPlaying)
            soap("av", "Play", "<Speed>1</Speed>");
    });
    m_pollTimer.start();
    return true;
}

void SpeakerController::play() {
    if (m_loadRefused) {
        songFailed();
        return;
    }
    m_wantPlaying = true;
    m_playConfirmed = false;
    ++m_commandRevision;
    m_loadClock.start();
    checkStartLater();
    if (m_cast) {
        m_cast->play();
        return;
    }
    // Until the speaker takes the new song, Play would act on the old one; taking it starts the new one instead.
    if (m_uriSet)
        soap("av", "Play", "<Speed>1</Speed>");
}

void SpeakerController::pause() {
    m_wantPlaying = false;
    ++m_commandRevision;
    if (m_cast) {
        m_cast->pause();
        return;
    }
    if (m_uriSet)
        soap("av", "Pause", {});
}

void SpeakerController::seek(qint64 positionMs) {
    m_positionMs = positionMs;
    if (m_cast) {
        m_cast->seek(positionMs);
        return;
    }
    // Most renderers only seek once a song is playing; until then the seek waits.
    if (!m_seenPlaying) {
        m_pendingSeekMs = positionMs;
        return;
    }
    soap("av", "Seek", "<Unit>REL_TIME</Unit><Target>" + dlnaTime(positionMs) + "</Target>");
}

void SpeakerController::setVolume(float volume) {
    if (m_cast) {
        m_cast->setVolume(volume);
        return;
    }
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
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("text/xml; charset=\"utf-8\""));
    request.setRawHeader("SOAPACTION", ('"' + serviceType + '#' + action + '"').toUtf8());
    request.setTransferTimeout(4000);
    QNetworkReply *reply = m_net->post(request, soapEnvelope(serviceType, action, arguments));
    reply->setReadBufferSize(maxReplyBytes);
    const quint64 generation = m_generation;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, answered] {
        reply->deleteLater();
        // An answer about a speaker or song no longer current changes nothing.
        if (answered && generation == m_generation)
            // Redirects aren't followed, so a redirect answer means the command wasn't carried out.
            answered(reply->error() == QNetworkReply::NoError &&
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 == 2,
                     reply->readAll());
    });
}

void SpeakerController::poll() {
    if (!m_uriSet)
        return;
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
        if (m_seenPlaying && !m_loadRefused && position >= 0) {
            m_positionMs = position;
            emit positionChanged(position, dlnaMs(soapValue(answer, u"TrackDuration")));
        }
    });
    soap("av", "GetTransportInfo", {},
         [this, revision = m_commandRevision, number = ++m_transportPolls](bool ok, const QByteArray &answer) {
             // A reply older than one already handled says nothing new, whether it failed or not.
             if (number < m_transportApplied)
                 return;
             m_transportApplied = number;
             // Counted apart from position polls, which can keep answering while these fail.
             if (!ok) {
                 if (++m_failedTransportPolls >= kFailedPollsBeforeLost)
                     dropSpeaker(tr("Lost connection to %1").arg(activeName()));
                 return;
             }
             m_failedTransportPolls = 0;
             if (revision != m_commandRevision)
                 return;
             const QString state = soapValue(answer, u"CurrentTransportState");
             if (state == u"PLAYING") {
                 m_playConfirmed = true;
                 m_wantPlaying = true;
                 if (!m_seenPlaying) {
                     m_seenPlaying = true;
                     m_failedSongs = 0;
                     if (m_pendingSeekMs > 0)
                         seek(std::exchange(m_pendingSeekMs, 0));
                 }
                 emit playingChanged(true);
             } else if (state == u"PAUSED_PLAYBACK") {
                 // Paused on the speaker itself, which can stop later; that isn't the end of the song. One
                 // that never started is still waited for.
                 if (m_playConfirmed)
                     m_wantPlaying = false;
                 emit playingChanged(false);
             } else if (state == u"STOPPED" || state == u"NO_MEDIA_PRESENT") {
                 if (m_seenPlaying && m_wantPlaying) {
                     m_seenPlaying = false;
                     m_wantPlaying = false;
                     // Before ended(), so a next song's playing state isn't overwritten.
                     emit playingChanged(false);
                     emit ended();
                     return;
                 }
             }
         });
}

// A song that hasn't started in time won't, whether the speaker stopped, is still getting ready or keeps answering
// with errors. Play restarts the clock, so an earlier deadline from before a pause lets it be.
void SpeakerController::checkStartLater() {
    QTimer::singleShot(kStartTimeoutMs, Qt::PreciseTimer, this, [this, generation = m_generation] {
        if (generation == m_generation && m_wantPlaying && !m_playConfirmed && m_loadClock.elapsed() >= kStartTimeoutMs)
            songFailed();
    });
}

void SpeakerController::songFailed() {
    m_wantPlaying = false;
    m_seenPlaying = false;
    if (++m_failedSongs >= kFailedSongsBeforeStop) {
        dropSpeaker(tr("%1 couldn't play the last few songs").arg(activeName()));
        return;
    }
    emit message(tr("%1 couldn't play this song, so it was skipped").arg(activeName()));
    emit songRefused();
}

void SpeakerController::castStatus(const QString &state, const QString &idleReason, qint64 positionMs,
                                   qint64 durationMs) {
    if (state == u"IDLE") {
        if (idleReason == u"FINISHED" && m_seenPlaying) {
            m_seenPlaying = false;
            m_wantPlaying = false;
            emit playingChanged(false);
            emit ended();
        } else if (idleReason == u"ERROR") {
            if (m_wantPlaying)
                songFailed();
            else
                m_loadRefused = true;
        } else if (idleReason == u"CANCELLED" && m_seenPlaying) {
            // Stopped from the speaker or another phone, so playback comes back here, paused where it was.
            dropSpeaker(tr("%1 was stopped").arg(activeName()));
        }
        return;
    }
    if (state == u"PLAYING")
        m_playConfirmed = true;
    if (state == u"PLAYING" && !m_seenPlaying) {
        m_seenPlaying = true;
        m_failedSongs = 0;
    }
    if (state == u"PLAYING" || state == u"PAUSED")
        emit playingChanged(state == u"PLAYING");
    // A refused song left the last one on the speaker, whose position isn't this song's.
    if (m_loadRefused)
        return;
    m_positionMs = positionMs;
    emit positionChanged(positionMs, durationMs);
}

// A speaker left behind can hold its connection open, and mustn't go on receiving the song.
void SpeakerController::closeMediaConnections() {
    for (QTcpSocket *socket : m_server.findChildren<QTcpSocket *>())
        socket->abort();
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
        const QByteArray path = requestLine.value(1);
        if (!m_served.coverToken.isEmpty() && path == '/' + m_served.coverToken.toLatin1() && method == "GET") {
            streamFile(socket, m_served.coverPath,
                       m_served.coverPath.endsWith(u".png", Qt::CaseInsensitive) ? QByteArray("image/png")
                                                                                 : QByteArray("image/jpeg"),
                       {});
            return;
        }
        if (m_served.token.isEmpty() || path != '/' + m_served.token.toLatin1() ||
            (method != "GET" && method != "HEAD")) {
            socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        if (!m_served.filePath.isEmpty() && !QFileInfo(m_served.filePath).isReadable()) {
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
    // An error status is passed on at once, rather than after a body that may never finish arriving.
    connect(reply, &QNetworkReply::metaDataChanged, socket, [socket, reply] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() < 400)
            return;
        reply->disconnect(socket);
        socket->write("HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->disconnectFromHost();
        reply->abort();
    });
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
    check.expect(rendererFrom(QByteArray(description).replace("/av/control", "http://10.0.0.5/av"),
                              QUrl("http://192.168.1.9:1400/desc.xml"))
                     .isEmpty(),
                 "refuses a speaker that sends playback to another device");
    check.expect(rendererFrom(QByteArray(description).replace("MediaRenderer", "MediaServer"), {}).isEmpty(),
                 "leaves out devices that can't play");
    const QString metadata = didl({{"title", "A & B"}, {"artist", "<C>"}}, "http://x/1.mp3", "audio/mpeg", {});
    check.expect(metadata.contains("A &amp; B") && metadata.contains("&lt;C&gt;") && metadata.contains("audio/mpeg"),
                 "escapes the song's details");
    check.expect(soapValue(R"(<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body>)"
                           R"(<u:R xmlns:u="urn:x"><RelTime>0:00:05</RelTime></u:R></s:Body></s:Envelope>)",
                           u"RelTime") == "0:00:05",
                 "reads a speaker's answer");
    QByteArray answer("\0\0\x84\0\0\0\0\x01\0\0\0\x02", 12);
    const auto name = [](const QList<QByteArray> &labels) {
        QByteArray out;
        for (const QByteArray &label : labels)
            out += char(label.size()) + label;
        return out + '\0';
    };
    const auto record = [](const QByteArray &owner, quint16 type, const QByteArray &data) {
        QByteArray out = owner;
        out += char(type >> 8);
        out += char(type & 0xff);
        out += QByteArray("\0\x01\0\0\0\x78", 6);
        out += char(data.size() >> 8);
        out += char(data.size() & 0xff);
        return out + data;
    };
    const QByteArray instance = name({"Living-Room-abc", "_googlecast", "_tcp", "local"});
    const QByteArray host = name({"abc", "local"});
    answer += record(instance, 33, QByteArray("\0\0\0\0\x1f\x49", 6) + host);
    answer += record(instance, 16, QByteArray("\x05id=42") + "\x0e" + "fn=Living Room");
    answer += record(host, 1, QByteArray("\xc0\xa8\x01\x07", 4));
    const QList<QVariantMap> casts = castDevicesFrom(answer, QHostAddress("192.168.1.99"));
    check.expect(casts.size() == 1 && casts.value(0).value("name") == "Living Room" &&
                     casts.value(0).value("id") == "cast:42",
                 "finds a Chromecast's name");
    check.expect(casts.value(0).value("host") == "192.168.1.7" && casts.value(0).value("port").toInt() == 8009,
                 "finds where to reach a Chromecast");
    check.expect(castDevicesFrom(answer.left(30), {}).isEmpty(), "ignores a cut-off answer");
    check.expect(CastSession::selfCheck(), "chromecast messages");
    return check.passed();
}
