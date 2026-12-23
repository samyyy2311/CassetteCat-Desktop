#include "mpris_controller.h"
#include "mpris_adaptor.h"
#include "player_controller.h"
#include "self_check.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QStringList>
#include <QUrl>

#ifdef CASSETTECAT_HAVE_DBUS
#include <QDBusObjectPath>
#endif

MprisController::MprisController(PlayerController *player, QObject *parent) : QObject(parent), m_player(player) {
    if (m_player) {
        connect(m_player, &PlayerController::currentTrackChanged, this, &MprisController::onTrackChanged);
        connect(m_player, &PlayerController::durationChanged, this, &MprisController::onTrackChanged);
        connect(m_player, &PlayerController::isPlayingChanged, this, &MprisController::onPlayingChanged);
        connect(m_player, &PlayerController::volumeChanged, this, &MprisController::onVolumeChanged);
        connect(m_player, &PlayerController::shuffleEnabledChanged, this, &MprisController::onShuffleChanged);
        connect(m_player, &PlayerController::positionChanged, this, &MprisController::onPositionChanged);
        connect(this, &MprisController::seekRequested, m_player, &PlayerController::seek);
    }
}

MprisController::~MprisController() {
    destroyLinuxMprisBackend(m_backend);
    m_backend = nullptr;
}

void MprisController::initialize() {
    if (!m_backend) {
        m_backend = createLinuxMprisBackend(this, m_player);
    }
}

int MprisController::repeatMode() const {
    return m_repeatMode;
}

void MprisController::setRepeatMode(int mode) {
    if (m_repeatMode == mode)
        return;
    m_repeatMode = mode;
    emit repeatModeChanged(mode);
    notifyLinuxMprisLoopStatusChanged(m_backend);
}

// Server songs carry no cover of their own.
QVariantMap MprisController::withCover(QVariantMap track) const {
    const QString filePath = track.value(QStringLiteral("filePath")).toString();
    if (m_coverLookup && track.value(QStringLiteral("artworkUrl")).toString().isEmpty() &&
        (filePath.startsWith(u"subsonic:") || filePath.startsWith(u"jellyfin:")))
        track.insert(QStringLiteral("artworkUrl"), m_coverLookup(filePath));
    return track;
}

void MprisController::refreshCover() {
    if (m_player && withCover(m_player->currentTrack()).value(QStringLiteral("artworkUrl")).toString() != m_shownCover)
        onTrackChanged();
}

void MprisController::onTrackChanged() {
    if (m_player)
        m_shownCover = withCover(m_player->currentTrack()).value(QStringLiteral("artworkUrl")).toString();
    followPosition();
    notifyLinuxMprisTrackChanged(m_backend);
}

void MprisController::onPlayingChanged() {
    followPosition();
    notifyLinuxMprisPlayingChanged(m_backend);
}

void MprisController::onVolumeChanged() {
    notifyLinuxMprisVolumeChanged(m_backend);
}

void MprisController::onShuffleChanged() {
    notifyLinuxMprisShuffleChanged(m_backend);
}

// Desktops extrapolate from the last position, so jumps are reported.
void MprisController::onPositionChanged() {
    const qint64 position = m_player->position();
    const qint64 expected =
        m_position + (m_player->isPlaying() && m_positionAge.isValid() ? m_positionAge.elapsed() : 0);
    if (qAbs(position - expected) > 1000)
        notifyLinuxMprisSeeked(m_backend, position * 1000);
    followPosition();
}

void MprisController::followPosition() {
    m_position = m_player->position();
    m_positionAge.start();
}

QString MprisController::playbackStatusString(bool isPlaying, bool hasTrack) {
    if (isPlaying)
        return QStringLiteral("Playing");
    if (hasTrack)
        return QStringLiteral("Paused");
    return QStringLiteral("Stopped");
}

QString MprisController::loopStatusString(int repeatMode) {
    switch (repeatMode) {
    case 2:
        return QStringLiteral("Track");
    case 1:
        return QStringLiteral("Playlist");
    default:
        return QStringLiteral("None");
    }
}

int MprisController::loopStatusToRepeatMode(const QString &loopStatus) {
    if (loopStatus.compare(QLatin1String("Track"), Qt::CaseInsensitive) == 0)
        return 2;
    if (loopStatus.compare(QLatin1String("Playlist"), Qt::CaseInsensitive) == 0)
        return 1;
    return 0;
}

namespace {
QVariant trackIdValue(const QString &path) {
#ifdef CASSETTECAT_HAVE_DBUS
    return QVariant::fromValue(QDBusObjectPath(path));
#else
    return path;
#endif
}

// MPRIS takes a URL; missing covers are left out.
QString mprisArtUrl(const QString &artworkUrl) {
    if (artworkUrl.startsWith(QLatin1String("http://")) || artworkUrl.startsWith(QLatin1String("https://")) ||
        artworkUrl.startsWith(QLatin1String("file://")))
        return artworkUrl;
    return QFileInfo::exists(artworkUrl) ? QUrl::fromLocalFile(artworkUrl).toString() : QString();
}
} // namespace

QVariantMap MprisController::buildMetadata(const QVariantMap &track, qint64 durationMs) {
    QVariantMap meta;
    if (track.isEmpty()) {
        meta.insert(QStringLiteral("mpris:trackid"),
                    trackIdValue(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack")));
        return meta;
    }

    const QString title = track.value(QStringLiteral("title")).toString().trimmed().isEmpty()
                              ? track.value(QStringLiteral("fileName")).toString()
                              : track.value(QStringLiteral("title")).toString();
    if (!title.isEmpty()) {
        meta.insert(QStringLiteral("xesam:title"), title);
    }

    const QString artist = track.value(QStringLiteral("artist")).toString().trimmed();
    if (!artist.isEmpty()) {
        const QStringList artistList{artist};
        meta.insert(QStringLiteral("xesam:artist"), artistList);
        meta.insert(QStringLiteral("xesam:albumArtist"), artistList);
    }

    const QString album = track.value(QStringLiteral("album")).toString().trimmed();
    if (!album.isEmpty()) {
        meta.insert(QStringLiteral("xesam:album"), album);
    }

    if (durationMs > 0) {
        meta.insert(QStringLiteral("mpris:length"), static_cast<qlonglong>(durationMs) * 1000);
    }

    const QString artUrl = mprisArtUrl(track.value(QStringLiteral("artworkUrl")).toString().trimmed());
    if (!artUrl.isEmpty())
        meta.insert(QStringLiteral("mpris:artUrl"), artUrl);

    const QString filePath = track.value(QStringLiteral("filePath")).toString().trimmed();
    const QString streamUrl = track.value(QStringLiteral("streamUrl")).toString().trimmed();
    // Radio paths are URLs and server ids mean nothing outside the app.
    const bool web = filePath.startsWith(u"http://") || filePath.startsWith(u"https://");
    const bool onServer = filePath.startsWith(u"subsonic:") || filePath.startsWith(u"jellyfin:");
    const QString url = filePath.isEmpty() || onServer ? streamUrl
                        : web                          ? filePath
                                                       : QUrl::fromLocalFile(filePath).toString();
    if (!url.isEmpty())
        meta.insert(QStringLiteral("xesam:url"), url);

    const QString pathSource = !filePath.isEmpty() ? filePath : (!streamUrl.isEmpty() ? streamUrl : title);
    const QString trackId =
        QStringLiteral("/io/github/samyyy2311/CassetteCat/Track/") +
        QString::fromLatin1(QCryptographicHash::hash(pathSource.toUtf8(), QCryptographicHash::Sha1).toHex());
    meta.insert(QStringLiteral("mpris:trackid"), trackIdValue(trackId));
    return meta;
}

bool MprisController::selfCheck() {
    SelfCheck check("MPRIS");
    check.expect(playbackStatusString(true, true) == QLatin1String("Playing"), "reports playing");
    check.expect(playbackStatusString(false, true) == QLatin1String("Paused"), "reports paused");
    check.expect(playbackStatusString(false, false) == QLatin1String("Stopped"), "reports stopped");
    check.expect(loopStatusString(0) == QLatin1String("None"), "reports repeat off");
    check.expect(loopStatusToRepeatMode(QStringLiteral("None")) == 0, "turns repeat off");
    check.expect(loopStatusString(1) == QLatin1String("Playlist"), "reports repeat all");
    check.expect(loopStatusToRepeatMode(QStringLiteral("Playlist")) == 1, "repeats all");
    check.expect(loopStatusString(2) == QLatin1String("Track"), "reports repeat one");
    check.expect(loopStatusToRepeatMode(QStringLiteral("Track")) == 2, "repeats one");

    const auto trackId = [](const QVariantMap &metadata) {
#ifdef CASSETTECAT_HAVE_DBUS
        return metadata.value(QStringLiteral("mpris:trackid")).value<QDBusObjectPath>().path();
#else
        return metadata.value(QStringLiteral("mpris:trackid")).toString();
#endif
    };
    check.expect(trackId(buildMetadata(QVariantMap(), 0)) == QLatin1String("/org/mpris/MediaPlayer2/TrackList/NoTrack"),
                 "names no track when nothing plays");

    QVariantMap sampleTrack;
    sampleTrack.insert(QStringLiteral("title"), QStringLiteral("Test Song"));
    sampleTrack.insert(QStringLiteral("artist"), QStringLiteral("Test Artist"));
    sampleTrack.insert(QStringLiteral("album"), QStringLiteral("Test Album"));
    sampleTrack.insert(QStringLiteral("filePath"), QStringLiteral("/music/test.flac"));
    sampleTrack.insert(QStringLiteral("artworkUrl"), QStringLiteral("https://example.com/cover.jpg"));
    check.expect(buildMetadata({{"filePath", "https://radio.example/live"}}, 0).value("xesam:url") ==
                         "https://radio.example/live" &&
                     !buildMetadata({{"filePath", "subsonic:12"}}, 0).contains("xesam:url"),
                 "gives a station's address and no address for a server song");
    MprisController covers(nullptr);
    covers.setCoverLookup([](const QString &) { return QStringLiteral("file:///covers/server.jpg"); });
    check.expect(buildMetadata(covers.withCover({{"filePath", "jellyfin:12"}}), 0).value("mpris:artUrl") ==
                         "file:///covers/server.jpg" &&
                     covers.withCover(sampleTrack).value("artworkUrl") == "https://example.com/cover.jpg",
                 "gives a server song the computer's copy of its cover");
    const QVariantMap fullMeta = buildMetadata(sampleTrack, 120000);
    const QString expectedTrackId =
        QStringLiteral("/io/github/samyyy2311/CassetteCat/Track/") +
        QString::fromLatin1(QCryptographicHash::hash(QByteArray("/music/test.flac"), QCryptographicHash::Sha1).toHex());
    check.expect(trackId(fullMeta) == expectedTrackId, "names the track by its file");
    check.expect(fullMeta.value(QStringLiteral("xesam:title")).toString() == QLatin1String("Test Song"), "title");
    check.expect(fullMeta.value(QStringLiteral("xesam:album")).toString() == QLatin1String("Test Album"), "album");
    check.expect(fullMeta.value(QStringLiteral("xesam:artist")).toStringList() ==
                     QStringList{QStringLiteral("Test Artist")},
                 "artist");
    check.expect(fullMeta.value(QStringLiteral("mpris:length")).toLongLong() == 120000000LL, "length in microseconds");
    check.expect(fullMeta.value(QStringLiteral("mpris:artUrl")).toString() ==
                     QLatin1String("https://example.com/cover.jpg"),
                 "cover");
    check.expect(fullMeta.value(QStringLiteral("xesam:url")).toString() ==
                     QUrl::fromLocalFile(QStringLiteral("/music/test.flac")).toString(),
                 "file link");

    PlayerController player;
    MprisController mpris(&player);
    mpris.m_position = 5000;
    emit player.isPlayingChanged();
    check.expect(mpris.m_position == player.position(), "counts on from where a song resumes");
    mpris.m_position = 5000;
    emit player.currentTrackChanged();
    check.expect(mpris.m_position == player.position(), "counts on from where a new song starts");
    return check.passed();
}
