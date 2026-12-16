#include "player_controller.h"

#include "app_paths.h"
#include "audio_pipeline.h"
#include "app_settings.h"
#include "audio_metadata.h"
#include "streaming.h"
#include "self_check.h"
#include "speakers.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QAudioBufferOutput>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioOutput>
#include <QMediaDevices>
#include <QBuffer>
#include <QDataStream>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QMediaPlayer>
#include <QRegularExpression>
#include <QPointer>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace {

bool isNetworkStream(const QUrl &url) {
    return url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https");
}

using Filter = AudioPipeline::Filter;
using FilterType = AudioPipeline::FilterType;

const QHash<QString, FilterType> kFilterTypes{
    {"peak", FilterType::Peak}, {"lowShelf", FilterType::LowShelf}, {"highShelf", FilterType::HighShelf}};

// Drops unknown filter types and brings values into range, so a hand-edited or imported setting can't misbehave.
std::pair<std::vector<Filter>, QVariantMap> normalizedAdvanced(const QVariantMap &advanced) {
    std::vector<Filter> filters;
    QVariantList saved;
    for (const QVariant &value : advanced.value("filters").toList()) {
        const QVariantMap filter = value.toMap();
        const QString type = filter.value("type").toString();
        if (!kFilterTypes.contains(type) || int(filters.size()) == AudioPipeline::kMaxFilters)
            continue;
        const Filter f{kFilterTypes.value(type), std::clamp(filter.value("hz").toDouble(), 20.0, 20000.0),
                       std::clamp(filter.value("gain").toDouble(), -20.0, 20.0),
                       std::clamp(filter.value("q", 1.0).toDouble(), 0.1, 10.0)};
        filters.push_back(f);
        saved.append(QVariantMap{{"type", type}, {"hz", f.hz}, {"gain", f.gainDb}, {"q", f.q}});
    }
    const double preamp = std::clamp(advanced.value("preamp").toDouble(), -30.0, 12.0);
    return {filters, QVariantMap{{"preamp", preamp}, {"filters", saved}}};
}

QString outputKey(const QAudioDevice &device) {
    return QString::fromLatin1(device.id().toHex());
}

} // namespace

PlayerController::PlayerController(QObject *parent, StreamingController *streaming)
    : QObject(parent), m_pipeline(new AudioPipeline(this)), m_mediaDevices(new QMediaDevices(this)),
      m_player(new QMediaPlayer(this)), m_streaming(streaming) {
    m_player->setAudioBufferOutput(m_pipeline->addSource());
    m_pipeline->setMeteredSource(m_player->audioBufferOutput());
    m_replayGainMode = SettingsController::globalValue("player/replayGainMode", QStringLiteral("off")).toString();
    m_baseVolume = std::clamp(SettingsController::globalValue("player/volume", 1.0f).toFloat(), 0.0f, 1.0f);
    applyEffectiveVolume();
    connect(m_mediaDevices, &QMediaDevices::audioOutputsChanged, this, [this] {
        applyAudioDevice();
        emit audioOutputsChanged();
    });

    m_fadingPlayer = new QMediaPlayer(this);
    m_fadingPlayer->setAudioBufferOutput(m_pipeline->addSource());
    m_pipeline->setGain(m_fadingPlayer->audioBufferOutput(), 0.0f);
    connectPlayer(m_player);
    connectPlayer(m_fadingPlayer);
    m_equalizer = SettingsController::globalValue("player/equalizer").toMap();
    // The curve saved for this output wins, so the one used last doesn't overwrite it.
    if (equalizerPerOutput())
        useOutputEqualizer();
    else
        setEqualizer(m_equalizer);
    connect(this, &PlayerController::audioDeviceChanged, this, &PlayerController::useOutputEqualizer);

    connect(m_pipeline, &AudioPipeline::levelReceived, this, [this](double rms) {
        if (m_meterEnabled)
            setAudioLevel(std::clamp(rms * 3.0, 0.0, 1.0));
    });
    connect(m_pipeline, &AudioPipeline::spectrumReceived, this, [this](const QList<float> &bands) {
        if (!m_spectrumEnabled || !m_isPlaying)
            return;
        m_spectrum.resize(bands.size());
        // Bars rise at once and fall back gradually, so they read as movement rather than flicker.
        for (qsizetype i = 0; i < bands.size(); ++i)
            m_spectrum[i] = std::max(qreal(bands[i]), m_spectrum[i] * 0.82);
        emit spectrumChanged();
    });

    m_fadeTimer = new QTimer(this);
    m_fadeTimer->setInterval(40);
    connect(m_fadeTimer, &QTimer::timeout, this, [this] {
        const float progress = std::min(1.0f, float(m_fadeClock.elapsed()) / float(std::max(1, m_activeFadeMs)));
        m_fadeIn = progress;
        applyEffectiveVolume();
        m_pipeline->setGain(m_fadingPlayer->audioBufferOutput(), m_fadingGain * m_baseVolume * (1.0f - progress));
        if (progress >= 1.0f)
            finishCrossfade();
    });
    connect(this, &PlayerController::currentTrackChanged, this, &PlayerController::loadWaveform);
}

void PlayerController::connectPlayer(QMediaPlayer *player) {
    // Both players stay connected, and only the one playing now is listened to.
    connect(player, &QMediaPlayer::playbackStateChanged, this, [this, player](QMediaPlayer::PlaybackState state) {
        if (player == m_player)
            onPlaybackStateChanged(state);
    });
    connect(player, &QMediaPlayer::mediaStatusChanged, this, [this, player](QMediaPlayer::MediaStatus status) {
        if (player == m_player)
            onMediaStatusChanged(status);
    });
    connect(player, &QMediaPlayer::errorOccurred, this, [this, player](QMediaPlayer::Error, const QString &message) {
        if (player == m_player)
            onPlayerError(message);
    });
    connect(player, &QMediaPlayer::positionChanged, this, [this, player](qint64 pos) {
        if (player == m_player)
            onPlayerPosition(pos);
    });
    connect(player, &QMediaPlayer::durationChanged, this, [this, player](qint64 dur) {
        if (player != m_player)
            return;
        m_duration = dur;
        emit durationChanged();
    });
}

void PlayerController::onPlaybackStateChanged(QMediaPlayer::PlaybackState state) {
    const bool wasPlaying = m_isPlaying;
    const bool playing = (state == QMediaPlayer::PlayingState);
    qInfo().noquote() << "[PLAYER] state=" << static_cast<int>(state) << "positionMs=" << m_player->position()
                      << "track=" << m_currentTrack.value("filePath").toString();
    // Between two songs the player stops for a moment; that only counts as stopping if no song follows.
    const bool naturalEnd = state == QMediaPlayer::StoppedState && m_player->mediaStatus() == QMediaPlayer::EndOfMedia;
    // A pause ends a song change too, or pausing while the next song opened kept it showing as playing.
    if (playing || state == QMediaPlayer::PausedState)
        m_switchingTrack = false;
    if (!m_switchingTrack && !naturalEnd)
        setPlaying(playing);
    if (state == QMediaPlayer::PausedState)
        emit paused();
    followPlaybackState(playing, naturalEnd);
    resumeIfUnexpected(state, wasPlaying);
    if (playing || state == QMediaPlayer::PausedState)
        m_pauseExpected = false;
}

void PlayerController::followPlaybackState(bool playing, bool naturalEnd) {
    if (playing) {
        m_pipeline->setPaused(false);
        return;
    }
    // During a song change the device keeps running, so the next song follows without it stopping and starting.
    if (m_switchingTrack)
        return;
    if (!naturalEnd) {
        m_pipeline->setPaused(true);
        return;
    }
    // At a song's natural end the queued audio plays out while the next song opens.
    QTimer::singleShot(1500, this, [this] {
        if (!m_casting && m_player->playbackState() != QMediaPlayer::PlayingState && !m_fadeTimer->isActive()) {
            setPlaying(false);
            m_pipeline->setPaused(true);
        }
    });
}

// The audio backend sometimes stops or pauses on its own; playback carries on unless the app asked for it.
void PlayerController::resumeIfUnexpected(QMediaPlayer::PlaybackState state, bool wasPlaying) {
    // A file that can't be played stops every time, so it isn't tried again and again.
    if (m_casting || m_player->mediaStatus() == QMediaPlayer::InvalidMedia)
        return;
    if (state == QMediaPlayer::StoppedState && !m_pauseExpected && !m_currentTrack.isEmpty()) {
        const QString stoppedTrackPath = m_currentTrack.value("filePath").toString();
        QTimer::singleShot(75, this, [this, stoppedTrackPath] {
            if (m_casting || m_pauseExpected || m_currentTrack.value("filePath").toString() != stoppedTrackPath ||
                m_player->mediaStatus() == QMediaPlayer::InvalidMedia ||
                m_player->playbackState() == QMediaPlayer::PlayingState ||
                m_player->mediaStatus() == QMediaPlayer::EndOfMedia)
                return;
            qWarning().noquote() << "[PLAYER] unexpected backend stop; resuming positionMs=" << m_player->position();
            resumeStopped();
        });
    }
    if (state == QMediaPlayer::PausedState && wasPlaying && !m_pauseExpected &&
        m_player->mediaStatus() != QMediaPlayer::EndOfMedia) {
        qWarning() << "[PLAYER] unexpected backend pause; resuming";
        QTimer::singleShot(0, this, &PlayerController::resumeStopped);
    }
}

void PlayerController::resumeStopped() {
    if (m_lastResume.hasExpired())
        m_resumes = 0;
    if (m_resumes >= 3) {
        qWarning() << "[PLAYER] the song keeps stopping; leaving it stopped";
        return;
    }
    ++m_resumes;
    m_lastResume.setRemainingTime(60 * 1000);
    m_player->play();
}

void PlayerController::onMediaStatusChanged(QMediaPlayer::MediaStatus status) {
    qInfo().noquote() << "[PLAYER] mediaStatus=" << static_cast<int>(status) << "positionMs=" << m_player->position();
    const bool loaded = status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia;
    if (loaded && m_pendingRestorePositionMs > 0) {
        const qint64 targetPos = m_pendingRestorePositionMs;
        m_pendingRestorePositionMs = 0;
        m_pipeline->clear(m_player->audioBufferOutput());
        m_player->setPosition(targetPos);
        m_position = targetPos;
        emit positionChanged();
    }
    if (status == QMediaPlayer::EndOfMedia)
        emit trackEnded();
}

void PlayerController::onPlayerError(const QString &message) {
    qWarning().noquote() << "[PLAYER] error positionMs=" << m_player->position() << message;
    if (m_switchingTrack) {
        // Still counts as switching until the next song is loaded, so one that won't play either is skipped too.
        QTimer::singleShot(0, this, [this, loaded = m_tracksLoaded] {
            if (!m_switchingTrack || m_casting || m_tracksLoaded != loaded)
                return;
            skipUnplayable();
            if (m_tracksLoaded != loaded)
                return;
            m_switchingTrack = false;
            m_pipeline->setPaused(true);
        });
    }
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void PlayerController::onPlayerPosition(qint64 pos) {
    if (m_pendingRestorePositionMs > 0 && pos == 0)
        return;
    m_position = pos;
    if (pos > 0)
        m_skippedInARow = 0;
    emit positionChanged();
    if (m_crossfadeMs > 0 && !m_crossfadeReady && m_isPlaying && m_duration > 2 * m_crossfadeMs &&
        pos >= m_duration - m_crossfadeMs && !isNetworkStream(m_player->source())) {
        m_crossfadeReady = true;
        emit crossfadeReady();
    }
}

QVariantMap PlayerController::currentTrack() const {
    return m_currentTrack;
}
QString PlayerController::currentLyrics() const {
    return m_currentLyrics;
}
bool PlayerController::isPlaying() const {
    return m_isPlaying;
}
bool PlayerController::shuffleEnabled() const {
    return m_shuffleEnabled;
}
qreal PlayerController::audioLevel() const {
    return m_audioLevel;
}
bool PlayerController::audioMeterEnabled() const {
    return m_meterEnabled;
}
qint64 PlayerController::position() const {
    return m_position;
}
qint64 PlayerController::duration() const {
    return m_duration;
}
float PlayerController::volume() const {
    return m_baseVolume;
}
QString PlayerController::replayGainMode() const {
    return m_replayGainMode;
}
PlayerController::~PlayerController() {
    // The players hand audio to the pipeline from their own threads, so they go before it does.
    delete m_fadingPlayer;
    delete m_player;
}

QVariantList PlayerController::audioOutputs() const {
    QVariantList outputs;
    QVariantMap defaultDevice;
    defaultDevice.insert(QStringLiteral("value"), QString());
    defaultDevice.insert(QStringLiteral("label"), tr("System Default"));
    outputs.append(defaultDevice);

    for (const QAudioDevice &device : QMediaDevices::audioOutputs()) {
        QVariantMap output;
        output.insert(QStringLiteral("value"), QString::fromLatin1(device.id().toHex()));
        output.insert(QStringLiteral("label"), device.description());
        outputs.append(output);
    }
    return outputs;
}

QAudioDevice PlayerController::outputDevice() const {
    return m_pipeline->device();
}

QString PlayerController::audioDeviceId() const {
    return m_pipeline->device().id() == m_chosenDeviceId ? QString::fromLatin1(m_chosenDeviceId.toHex()) : QString();
}

void PlayerController::setAudioDevice(const QString &id) {
    m_chosenDeviceId = QByteArray::fromHex(id.toLatin1());
    applyAudioDevice();
}

void PlayerController::applyAudioDevice() {
    // A chosen device that is unplugged plays on the system default until it comes back.
    QAudioDevice device = QMediaDevices::defaultAudioOutput();
    for (const QAudioDevice &output : QMediaDevices::audioOutputs())
        if (output.id() == m_chosenDeviceId)
            device = output;
    m_pipeline->setDevice(device);
    emit audioDeviceChanged();
}
QString PlayerController::error() const {
    return m_error;
}

void PlayerController::setAudioMeterEnabled(bool enabled) {
    if (enabled == audioMeterEnabled())
        return;
    m_meterEnabled = enabled;
    if (!enabled)
        setAudioLevel(0.0);
    emit audioMeterEnabledChanged();
}

void PlayerController::setSpectrumEnabled(bool enabled) {
    if (enabled == m_spectrumEnabled)
        return;
    m_spectrumEnabled = enabled;
    m_pipeline->setSpectrumEnabled(enabled);
    if (!enabled && !m_spectrum.isEmpty()) {
        m_spectrum.clear();
        emit spectrumChanged();
    }
    emit spectrumEnabledChanged();
}

void PlayerController::setWaveformEnabled(bool enabled) {
    if (enabled == m_waveformEnabled)
        return;
    m_waveformEnabled = enabled;
    emit waveformEnabledChanged();
    loadWaveform();
}

void PlayerController::setWaveform(const QVariantList &waveform) {
    if (waveform == m_waveform)
        return;
    m_waveform = waveform;
    emit waveformChanged();
}

// Only files on this computer are read: a server song would have to be downloaded to read it.
void PlayerController::loadWaveform() {
    const QString path = m_waveformEnabled ? m_currentTrack.value("filePath").toString() : QString();
    if (path == m_waveformPath)
        return;
    m_waveformPath = path;
    if (m_waveformDecoder) {
        m_waveformDecoder->disconnect(this);
        m_waveformDecoder->deleteLater();
        m_waveformDecoder = nullptr;
    }
    m_waveformLoudness.clear();
    const QVariantList *cached = m_waveforms.object(path);
    setWaveform(cached ? *cached : QVariantList());
    if (cached || path.isEmpty() || StreamingController::isRemotePath(path) || isNetworkStream(QUrl(path)))
        return;

    // A low mono rate is plenty to tell loud from quiet, and keeps a long song quick to read.
    QAudioFormat format;
    format.setSampleFormat(QAudioFormat::Float);
    format.setChannelCount(1);
    format.setSampleRate(8000);
    auto *decoder = new QAudioDecoder(this);
    m_waveformDecoder = decoder;
    decoder->setAudioFormat(format);
    connect(decoder, &QAudioDecoder::bufferReady, this, [this, decoder] {
        const QAudioBuffer buffer = decoder->read();
        if (buffer.format().sampleFormat() != QAudioFormat::Float)
            return;
        const auto *samples = buffer.constData<float>();
        float sumSquares = 0.0f;
        for (qsizetype i = 0; i < buffer.sampleCount(); ++i)
            sumSquares += samples[i] * samples[i];
        if (buffer.sampleCount() > 0)
            m_waveformLoudness.append({buffer.startTime() + buffer.duration(), sumSquares / buffer.sampleCount()});
    });
    connect(decoder, &QAudioDecoder::finished, this, [this] {
        const qint64 lengthUs = m_waveformLoudness.isEmpty() ? 0 : m_waveformLoudness.constLast().first;
        const QVariantList bars = waveformBars(m_waveformLoudness, lengthUs);
        m_waveformLoudness.clear();
        if (bars.isEmpty())
            return;
        m_waveforms.insert(m_waveformPath, new QVariantList(bars));
        setWaveform(bars);
    });
    decoder->setSource(QUrl::fromLocalFile(path));
    decoder->start();
}

// Buffers are filed by where they end, and each bar shows its average loudness in decibels below the loudest bar,
// as loud masters peak near full scale throughout and only their average shows the song's shape.
QVariantList PlayerController::waveformBars(const QList<std::pair<qint64, float>> &meanSquares, qint64 lengthUs) {
    constexpr int kBars = 64;
    constexpr double kRangeDb = 12.0;
    if (lengthUs <= 0)
        return {};
    std::array<double, kBars> sums{};
    std::array<int, kBars> counts{};
    for (const auto &[endUs, meanSquare] : meanSquares) {
        const int bar = std::clamp(int((endUs - 1) * kBars / lengthUs), 0, kBars - 1);
        sums[bar] += meanSquare;
        ++counts[bar];
    }
    std::array<double, kBars> power{};
    for (int bar = 0; bar < kBars; ++bar)
        power[bar] = counts[bar] ? sums[bar] / counts[bar] : 0.0;
    const double loudest = *std::max_element(power.begin(), power.end());
    if (loudest <= 0.0)
        return {};
    QVariantList levels;
    levels.reserve(kBars);
    for (double bar : power)
        levels.append(bar > 0.0 ? std::clamp(1.0 + 10.0 * std::log10(bar / loudest) / kRangeDb, 0.0, 1.0) : 0.0);
    return levels;
}

bool PlayerController::selfCheck() {
    SelfCheck check("Player");
    check.expect(checkSettings(), "settings and meter");
    check.expect(checkRestore(), "restored track");
    check.expect(checkPlayback(), "playback");
    return check.passed();
}

bool PlayerController::checkSettings() {
    PlayerController player;
    SelfCheck check("Player settings");
    check.expect(!player.audioMeterEnabled(), "starts with the meter off");
    check.expect(isNetworkStream(QUrl(QStringLiteral("https://radio.example/live"))), "sees a network stream");
    check.expect(!isNetworkStream(QUrl::fromLocalFile(QStringLiteral("C:/music/track.flac"))), "sees a local file");
    check.expect(AudioPipeline::selfCheck(), "audio pipeline");

    const QVariantMap imported = equalizerFromText("Preamp: -6.4 dB\n"
                                                   "Filter 1: ON LSC Fc 105 Hz Gain 5.5 dB Q 0.70\n"
                                                   "Filter 2: OFF PK Fc 200 Hz Gain 3.0 dB Q 1.00\n"
                                                   "Filter 3: ON PK Fc 3000 Hz Gain -40 dB Q 2.00\n"
                                                   "Filter 4: ON BP Fc 500 Hz\n");
    const QVariantList importedFilters = imported.value("filters").toList();
    check.expect(imported.value("preamp").toDouble() == -6.4 && importedFilters.size() == 2,
                 "reads a profile's preamp and the filters that are on");
    check.expect(importedFilters.value(0).toMap().value("type") == "lowShelf" &&
                     importedFilters.value(0).toMap().value("q").toDouble() == 0.7,
                 "reads a shelf");
    check.expect(importedFilters.value(1).toMap().value("gain").toDouble() == -20, "keeps a gain in range");
    check.expect(imported.value("skipped").toInt() == 1, "counts the filters it can't use");
    QVariantMap kept = imported;
    kept.remove("skipped");
    check.expect(equalizerFromText(equalizerText(imported)) == kept, "writes a profile it can read back");
    check.expect(equalizerFromText("not a profile").isEmpty(), "finds no profile in other text");

    {
        PlayerController failing;
        int skipped = 0;
        connect(&failing, &PlayerController::trackUnplayable, &failing, [&] { ++skipped; });
        failing.playTrack({{"filePath", QDir::temp().filePath("cassettecat-missing.flac")}});
        check.expect(failing.m_switchingTrack, "can skip the first song played too");
        failing.stop();
        for (int i = 0; i < 12; ++i) {
            failing.m_switchingTrack = true;
            failing.onPlayerError("can't play");
            QCoreApplication::processEvents();
        }
        check.expect(skipped == 10 && !failing.m_switchingTrack, "skips songs that won't play, but not forever");
        failing.playTrack({{"filePath", QDir::temp().filePath("cassettecat-missing.flac")}});
        failing.stop();
        failing.m_switchingTrack = true;
        failing.onPlayerError("can't play");
        QCoreApplication::processEvents();
        check.expect(skipped == 11, "skips again once a song is started by hand");
    }

    {
        PlayerController stopping;
        for (int i = 0; i < 5; ++i)
            stopping.resumeStopped();
        check.expect(stopping.m_resumes == 3, "resumes a song that keeps stopping only a few times");
        stopping.m_lastResume.setRemainingTime(0);
        stopping.resumeStopped();
        check.expect(stopping.m_resumes == 1, "starts over once it has played for a while");
    }

    emit player.m_pipeline->levelReceived(0.25);
    check.expect(player.audioLevel() == 0.0, "ignores levels while the meter is off");
    for (int i = 0; i < 3; ++i) {
        player.setAudioMeterEnabled(true);
        emit player.m_pipeline->levelReceived(0.25);
        check.expect(player.audioMeterEnabled(), "turns the meter on");
        check.expect(qAbs(player.audioLevel() - 0.75) <= 0.001, "shows the level");
        player.setAudioMeterEnabled(false);
        emit player.m_pipeline->levelReceived(0.25);
        check.expect(!player.audioMeterEnabled(), "turns the meter off");
        check.expect(player.audioLevel() == 0.0, "clears the level");
    }
    check.expect(player.m_player->audioBufferOutput() != nullptr, "meters the main player");
    check.expect(player.m_fadingPlayer->audioBufferOutput() != nullptr, "meters the fading player");
    for (const QString &mode : {QStringLiteral("track"), QStringLiteral("album"), QStringLiteral("off")}) {
        player.setReplayGainMode(mode);
        check.expect(player.replayGainMode() == mode, "sets the ReplayGain mode");
    }
    check.expect(extractReplayGain(QString()) == 0.0f, "reads no gain from an empty tag");
    const QVariantList bars = waveformBars({{500000, 0.5f}, {1000000, 1.0f}}, 1000000);
    check.expect(bars.size() == 64 && qAbs(bars[31].toDouble() - 0.749) < 0.01 && bars[63].toDouble() == 1.0 &&
                     bars[0].toDouble() == 0.0,
                 "files loudness by time in decibels below the loudest");
    check.expect(waveformBars({{1000000, 0.0f}}, 1000000).isEmpty(), "draws no waveform for silence");
    return check.passed();
}

bool PlayerController::checkRestore() {
    PlayerController restored;
    SelfCheck check("Player restored track");
    const QString restoredPath = QStringLiteral("C:/music/restored.flac");
    restored.restoreTrack({{"filePath", restoredPath}, {"durationSeconds", 200}}, 42000);
    check.expect(restored.m_player->source().isEmpty(), "waits to open a restored song");
    check.expect(restored.position() == 42000, "shows a restored song's position");
    check.expect(restored.duration() == 200000, "shows a restored song's length");
    restored.seek(50000);
    restored.openDeferredSource();
    check.expect(restored.m_pendingRestorePositionMs == 50000, "keeps a seek made before opening");
    check.expect(restored.m_player->source() == QUrl::fromLocalFile(restoredPath), "opens the restored song");
    return check.passed();
}

bool PlayerController::checkPlayback() {
    SelfCheck check("Player playback");
    QByteArray pcm(128000, '\x20');
    QByteArray wave;
    QDataStream stream(&wave, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + pcm.size());
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(pcm.size());
    stream.writeRawData(pcm.constData(), pcm.size());

    // TagLib cannot open a QTemporaryFile path on Windows, so the file goes in a temporary folder.
    const QTemporaryDir waveDir;
    QFile waveFile(waveDir.filePath("format-check.wav"));
    const bool written = waveFile.open(QIODevice::WriteOnly) && waveFile.write(wave) == wave.size();
    check.expect(written, "writes a test file");
    if (!written)
        return false;
    waveFile.close();
    const QVariantMap waveFormat = readAudioFormat(waveFile.fileName());
    check.expect(waveFormat.value("label") == "16-bit · 8 kHz · WAV", "labels the format");
    check.expect(waveFormat.value("badgeLabel") == "Lossless", "marks lossless audio");
    check.expect(!waveFormat.value("isHiRes").toBool(), "doesn't mark CD-quality audio as hi-res");

    // The player reads from the buffer, so the buffer is declared first and outlives it.
    QBuffer source;
    source.setData(wave);
    source.open(QIODevice::ReadOnly);
    const auto waitFor = [](auto condition) {
        QEventLoop loop;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (condition())
                loop.quit();
        });
        poll.start(20);
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        return condition();
    };

    PlayerController player;
    player.m_baseVolume = 0.0f;
    player.applyEffectiveVolume();
    player.m_player->setSourceDevice(&source, QUrl("meter-check.wav"));
    player.m_player->play();
    check.expect(waitFor([&] { return player.position() > 100; }), "plays");
    player.setAudioMeterEnabled(true);
    check.expect(waitFor([&] { return player.audioLevel() > 0.1; }), "meters playback");
    const qint64 position = player.position();
    int crossfadeSignals = 0;
    connect(&player, &PlayerController::crossfadeReady, [&] { ++crossfadeSignals; });
    player.m_crossfadeMs = 2000;
    player.m_player->setPosition(6500);
    check.expect(waitFor([&] { return crossfadeSignals == 1 && player.position() > 7000; }),
                 "plays on past the crossfade point");
    check.expect(crossfadeSignals == 1, "starts the crossfade once");
    player.m_player->setPosition(position);
    player.setAudioMeterEnabled(false);
    check.expect(waitFor([&] { return player.position() > position + 100; }), "keeps playing after a seek back");
    check.expect(player.audioLevel() == 0.0, "clears the level when the meter turns off");
    check.expect(player.error().isEmpty(), "plays without errors");

    PlayerController reader;
    reader.restoreTrack({{"filePath", waveFile.fileName()}, {"durationSeconds", 8}});
    check.expect(reader.waveform().isEmpty(), "reads no waveform while the style is off");
    reader.setWaveformEnabled(true);
    check.expect(waitFor([&] { return reader.waveform().size() == 64; }), "reads a song's waveform");
    reader.setWaveformEnabled(false);
    check.expect(reader.waveform().isEmpty(), "clears the waveform when the style is off");
    reader.setWaveformEnabled(true);
    check.expect(reader.waveform().size() == 64, "keeps a read waveform");

    PreviewPlayer preview(&player, nullptr);
    bool ready = false;
    connect(&preview, &PreviewPlayer::ready, [&] { ready = true; });
    preview.load(waveFile.fileName());
    check.expect(waitFor([&] { return ready; }), "loads a preview");
    check.expect(preview.m_player->position() > 2000, "starts a preview a third of the way in");
    check.expect(preview.m_output->device() == player.outputDevice(), "plays a preview through the chosen output");
    preview.load({});
    check.expect(preview.path().isEmpty() && preview.m_player->source().isEmpty(), "stops a preview");
    return check.passed();
}

QString PlayerController::getLyrics(const QString &filePath) const {
    if (StreamingController::isRemotePath(filePath)) {
        return {};
    }
    return extractEmbeddedLyrics(filePath);
}

void PlayerController::setCurrentLyrics(const QString &lyrics) {
    if (m_currentLyrics == lyrics)
        return;
    m_currentLyrics = lyrics;
    emit currentLyricsChanged();
}

void PlayerController::setShuffleEnabled(bool enabled) {
    if (m_shuffleEnabled != enabled) {
        m_shuffleEnabled = enabled;
        emit shuffleEnabledChanged();
    }
}

void PlayerController::toggleShuffle() {
    setShuffleEnabled(!m_shuffleEnabled);
}

void PlayerController::setVolume(float vol) {
    if (!std::isfinite(vol))
        return;
    const float clamped = std::clamp(vol, 0.0f, 1.0f);
    const bool changed = !qFuzzyCompare(m_baseVolume, clamped);
    m_baseVolume = clamped;
    applyEffectiveVolume();
    // The volume limit caps speakers too; ReplayGain is left to the speaker.
    if (m_casting)
        m_speakers->setVolume(m_baseVolume * volumeLimit());
    if (changed) {
        emit volumeChanged();
    }
}

void PlayerController::applyEffectiveVolume() {
    m_pipeline->setGain(m_player->audioBufferOutput(), effectiveVolume() * m_fadeIn);
}

float PlayerController::effectiveVolume() const {
    float factor = 1.0f;
    if (m_replayGainMode != QStringLiteral("off") && !qFuzzyIsNull(m_currentReplayGainDb)) {
        factor = std::pow(10.0f, m_currentReplayGainDb / 20.0f);
        factor = std::clamp(factor, 0.05f, 2.0f);
    }
    return std::clamp(m_baseVolume * factor, 0.0f, 1.0f) * volumeLimit();
}

float PlayerController::volumeLimit() {
    // The volume limit scales everything down, so the slider keeps its full range and full volume plays at the limit.
    // It's squared because loudness follows the level in decibels: a straight 50% sounds only a little quieter,
    // while this turns 50% down by about 12 dB.
    if (!SettingsController::globalValue("player/volumeLimitEnabled", false).toBool())
        return 1.0f;
    const float limit =
        std::clamp(SettingsController::globalValue("player/maxVolumePercent", 80).toInt(), 10, 100) / 100.0f;
    return limit * limit;
}

void PlayerController::finishCrossfade() {
    m_fadeTimer->stop();
    m_fadingPlayer->stop();
    m_fadingPlayer->setSource(QUrl());
    m_pipeline->setGain(m_fadingPlayer->audioBufferOutput(), 0.0f);
    m_pipeline->clear(m_fadingPlayer->audioBufferOutput());
    m_fadeIn = 1.0f;
    applyEffectiveVolume();
}

void PlayerController::setReplayGainMode(const QString &mode) {
    if (m_replayGainMode == mode)
        return;
    m_replayGainMode = mode;
    const QString filePath = m_currentTrack.value("filePath").toString();
    if (m_replayGainMode != QStringLiteral("off") && !filePath.isEmpty() &&
        !StreamingController::isRemotePath(filePath)) {
        m_currentReplayGainDb = extractReplayGain(filePath, m_replayGainMode == QStringLiteral("album"));
    } else {
        m_currentReplayGainDb = 0.0f;
    }
    applyEffectiveVolume();
    emit replayGainModeChanged();
}

void PlayerController::setEqualizer(const QVariantMap &settings) {
    const auto clampDb = [](const QVariant &value) { return std::clamp(value.toFloat(), -12.0f, 12.0f); };
    const QVariantList requested = settings.value("bands").toList();
    std::vector<Filter> bandFilters;
    QVariantList saved;
    for (int i = 0; i < AudioPipeline::kBandCount; ++i) {
        const float gain = requested.size() == AudioPipeline::kBandCount ? clampDb(requested[i]) : 0.0f;
        // Peaking filters an octave wide.
        bandFilters.push_back({FilterType::Peak, double(AudioPipeline::kBandHz[i]), gain, 1.41});
        saved.append(gain);
    }
    const bool enabled = settings.value("enabled").toBool();
    const bool advancedMode = settings.value("mode") == QStringLiteral("advanced");
    const float preamp = clampDb(settings.value("preamp"));
    const auto [advancedFilters, advanced] = normalizedAdvanced(settings.value("advanced").toMap());
    if (advancedMode)
        m_pipeline->setEqualizer(enabled, advancedFilters, advanced.value("preamp").toFloat());
    else
        m_pipeline->setEqualizer(enabled, bandFilters, preamp);
    const QVariantMap normalized{{"enabled", enabled},
                                 {"mode", advancedMode ? QStringLiteral("advanced") : QStringLiteral("simple")},
                                 {"preset", settings.value("preset", QStringLiteral("Flat")).toString()},
                                 {"preamp", preamp},
                                 {"bands", saved},
                                 {"advanced", advanced}};
    if (equalizerPerOutput()) {
        QVariantMap profiles = SettingsController::globalValue("player/equalizerByOutput").toMap();
        profiles.insert(outputKey(m_pipeline->device()), normalized);
        SettingsController::setGlobalValue("player/equalizerByOutput", profiles);
    }
    if (normalized == m_equalizer)
        return;
    m_equalizer = normalized;
    SettingsController::setGlobalValue("player/equalizer", m_equalizer);
    emit equalizerChanged();
}

bool PlayerController::equalizerPerOutput() const {
    return SettingsController::globalValue("player/equalizerPerOutput", false).toBool();
}

void PlayerController::setEqualizerPerOutput(bool enabled) {
    if (enabled == equalizerPerOutput())
        return;
    SettingsController::setGlobalValue("player/equalizerPerOutput", enabled);
    // Turning it back on brings back this output's own curve rather than saving the shared one over it.
    useOutputEqualizer();
    emit equalizerChanged();
}

void PlayerController::useOutputEqualizer() {
    if (!equalizerPerOutput())
        return;
    const QVariant profile =
        SettingsController::globalValue("player/equalizerByOutput").toMap().value(outputKey(m_pipeline->device()));
    setEqualizer(profile.isValid() ? profile.toMap() : m_equalizer);
}

QVariantMap PlayerController::equalizerFromText(const QString &text) {
    static const QRegularExpression preampLine(R"(^\s*Preamp:\s*([+-]?[\d.]+)\s*dB\s*$)",
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression filterLine(
        R"(^\s*Filter\s*\d*\s*:\s*ON\s+([A-Z]+)\s+Fc\s+([\d.]+)\s*Hz(?:\s+Gain\s+([+-]?[\d.]+)\s*dB)?(?:\s+Q\s+([\d.]+))?\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    static const QHash<QString, QString> types{{"PK", "peak"},       {"PEQ", "peak"},     {"LS", "lowShelf"},
                                               {"LSC", "lowShelf"},  {"LSQ", "lowShelf"}, {"HS", "highShelf"},
                                               {"HSC", "highShelf"}, {"HSQ", "highShelf"}};
    static const QRegularExpression anyFilterLine(R"(^\s*Filter\s*\d*\s*:\s*ON\b)",
                                                  QRegularExpression::CaseInsensitiveOption);
    double preamp = 0;
    int listed = 0;
    QVariantList filters;
    for (const QString &line : text.split('\n')) {
        if (const QRegularExpressionMatch m = preampLine.match(line); m.hasMatch()) {
            preamp = m.captured(1).toDouble();
            continue;
        }
        listed += anyFilterLine.match(line).hasMatch();
        const QRegularExpressionMatch m = filterLine.match(line);
        const QString type = types.value(m.captured(1).toUpper());
        if (!m.hasMatch() || type.isEmpty())
            continue;
        const double q = m.captured(4).isEmpty() ? (type == "peak" ? 1.41 : 0.71) : m.captured(4).toDouble();
        filters.append(QVariantMap{
            {"type", type}, {"hz", m.captured(2).toDouble()}, {"gain", m.captured(3).toDouble()}, {"q", q}});
    }
    if (filters.isEmpty())
        return {};
    QVariantMap advanced = normalizedAdvanced({{"preamp", preamp}, {"filters", filters}}).second;
    if (const qsizetype skipped = listed - advanced.value("filters").toList().size(); skipped > 0)
        advanced.insert("skipped", skipped);
    return advanced;
}

QString PlayerController::equalizerText(const QVariantMap &advanced) {
    static const QHash<QString, QString> codes{{"peak", "PK"}, {"lowShelf", "LSC"}, {"highShelf", "HSC"}};
    const QVariantMap settings = normalizedAdvanced(advanced).second;
    QString text = QStringLiteral("Preamp: %1 dB\n").arg(settings.value("preamp").toDouble(), 0, 'f', 1);
    int number = 0;
    for (const QVariant &value : settings.value("filters").toList()) {
        const QVariantMap filter = value.toMap();
        text += QStringLiteral("Filter %1: ON %2 Fc %3 Hz Gain %4 dB Q %5\n")
                    .arg(++number)
                    .arg(codes.value(filter.value("type").toString()))
                    .arg(filter.value("hz").toDouble(), 0, 'f', 1)
                    .arg(filter.value("gain").toDouble(), 0, 'f', 2)
                    .arg(filter.value("q").toDouble(), 0, 'f', 2);
    }
    return text;
}

QVariantList PlayerController::equalizerCurve(const QVariantMap &advanced, int points) {
    const auto [filters, settings] = normalizedAdvanced(advanced);
    const double preamp = settings.value("preamp").toDouble();
    QVariantList curve;
    for (int i = 0; i < points; ++i) {
        const double hz = 20 * std::pow(1000.0, double(i) / std::max(1, points - 1));
        curve.append(preamp + AudioPipeline::responseDb(filters, hz));
    }
    return curve;
}

// From 1 Hz to just below half the pipeline's 48 kHz, past the drawn 20 Hz to 20 kHz, as a resonant shelf can peak
// outside it; sampled finely so a narrow peak between points isn't missed.
double PlayerController::equalizerPeakDb(const QVariantMap &advanced) {
    const std::vector<Filter> filters = normalizedAdvanced(advanced).first;
    double peak = 0;
    for (int i = 0; i < 8000; ++i)
        peak = std::max(peak, AudioPipeline::responseDb(filters, std::pow(23900.0, i / 7999.0)));
    return peak;
}

void PlayerController::restoreTrack(const QVariantMap &track, qint64 positionMs) {
    // Opening media costs tens of MB in the backend, so a restored track waits until playback is requested.
    if (!loadTrack(track))
        return;
    // stop() keeps the previous file open; clearing the source releases it until playback starts.
    m_player->setSource(QUrl());
    m_pendingRestorePositionMs = positionMs;
    m_position = positionMs;
    emit positionChanged();
    m_duration = track.value("durationSeconds").toLongLong() * 1000;
    emit durationChanged();
}

bool PlayerController::playTrack(const QVariantMap &track) {
    m_skippedInARow = 0;
    if (m_casting)
        return castTrack(track, -1, true);
    // The next track fades in on the other player while this one plays out: over the crossfade at a track's natural
    // end, and briefly when the song is changed mid-play so the switch isn't a hard cut.
    constexpr int songChangeFadeMs = 300;
    const bool playing = m_player->playbackState() == QMediaPlayer::PlayingState;
    const bool naturalEnd = m_crossfadeReady && m_crossfadeMs > 0 && m_position >= m_duration - m_crossfadeMs;
    const bool crossfade = playing && !isNetworkStream(m_player->source());
    m_activeFadeMs = naturalEnd ? m_crossfadeMs : songChangeFadeMs;
    // Read first, as a song changed while still fading in fades out from where it was.
    const float fadeIn = m_fadeIn;
    if (m_fadeTimer->isActive())
        finishCrossfade();
    if (crossfade) {
        // The outgoing track keeps its own ReplayGain but follows volume changes made during the fade.
        m_fadingGain = m_baseVolume > 0.0f ? effectiveVolume() * fadeIn / m_baseVolume : 1.0f;
        std::swap(m_player, m_fadingPlayer);
        m_pipeline->setMeteredSource(m_player->audioBufferOutput());
        m_fadeIn = 0.0f;
    }
    m_pendingRestorePositionMs = 0;
    m_switchingTrack = true;
    if (!loadTrack(track)) {
        m_switchingTrack = false;
        if (crossfade) {
            std::swap(m_player, m_fadingPlayer);
            m_pipeline->setMeteredSource(m_player->audioBufferOutput());
            m_pipeline->setGain(m_fadingPlayer->audioBufferOutput(), 0.0f);
            m_fadeIn = 1.0f;
            applyEffectiveVolume();
        }
        return false;
    }
    openDeferredSource();
    m_pauseExpected = false;
    m_player->play();
    if (crossfade) {
        m_fadeClock.start();
        m_fadeTimer->start();
    }
    return true;
}

bool PlayerController::loadTrack(const QVariantMap &track) {
    const QString filePath = track.value("filePath").toString();
    if (filePath.isEmpty())
        return false;
    const QUrl mediaSource = resolveMediaSource(track);
    if (mediaSource.isEmpty())
        return false;

    m_currentTrack = track;
    ++m_tracksLoaded;
    m_resumes = 0;
    m_crossfadeReady = false;
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit errorChanged();
    }
    m_currentLyrics = track.value("lyrics").toString();
    // A song from the library comes with the lyrics in its file, or without any when it has none.
    if (!track.contains("lyrics") && !StreamingController::isRemotePath(filePath)) {
        m_currentLyrics = extractEmbeddedLyrics(filePath);
    }
    m_audioFormat.clear();
    m_position = 0;
    if (m_replayGainMode != QStringLiteral("off") && !StreamingController::isRemotePath(filePath)) {
        m_currentReplayGainDb = extractReplayGain(filePath, m_replayGainMode == QStringLiteral("album"));
    } else {
        m_currentReplayGainDb = 0.0f;
    }
    applyEffectiveVolume();
    // After a natural end the last of the previous song is still queued; the new one follows it without a gap.
    if (m_player->mediaStatus() != QMediaPlayer::EndOfMedia)
        m_pipeline->clear(m_player->audioBufferOutput());
    m_pauseExpected = true;
    m_player->stop();
    m_deferredSource = mediaSource;
    // The backend reports the real length once the file opens; until then the stored one stands in for it.
    m_duration = track.value("durationSeconds").toLongLong() * 1000;
    emit durationChanged();
    // Told only now the new file is staged, so a seek made on the change waits for it.
    emit currentTrackChanged();
    emit audioFormatChanged();
    emit currentLyricsChanged();
    emit positionChanged();
    if (mediaSource.isLocalFile())
        readTrackDetails(filePath);
    return true;
}

// Opening the file again for these can take a moment on a slow drive, and the song needn't wait for them.
void PlayerController::readTrackDetails(const QString &filePath) {
    const bool needsCover = m_currentTrack.value("artworkUrl").toString().isEmpty();
    QThreadPool::globalInstance()->start([self = QPointer(this), filePath, needsCover, loaded = m_tracksLoaded] {
        const QVariantMap format = readAudioFormat(filePath);
        const QString cover = needsCover ? extractEmbeddedArtwork(filePath, kFullArtworkSize) : QString();
        QMetaObject::invokeMethod(qApp, [self, format, cover, loaded] {
            if (!self || self->m_tracksLoaded != loaded)
                return;
            self->m_audioFormat = format;
            emit self->audioFormatChanged();
            if (!cover.isEmpty() && self->m_currentTrack.value("artworkUrl").toString().isEmpty()) {
                self->m_currentTrack.insert("artworkUrl", cover);
                emit self->currentTrackChanged();
            }
        });
    });
}

void PlayerController::openDeferredSource() {
    if (m_deferredSource.isEmpty())
        return;
    m_player->setSource(std::exchange(m_deferredSource, QUrl()));
    m_player->setActiveVideoTrack(-1);
}

void PlayerController::togglePlay() {
    if (m_casting) {
        m_isPlaying ? pause() : play();
    } else if (!m_deferredSource.isEmpty()) {
        play();
    } else if (m_player->playbackState() == QMediaPlayer::PlayingState) {
        qInfo().noquote() << "[PLAYER] pause source=toggle positionMs=" << m_player->position();
        if (m_fadeTimer->isActive())
            finishCrossfade();
        m_pauseExpected = true;
        m_player->pause();
    } else if (m_player->playbackState() == QMediaPlayer::PausedState) {
        m_player->play();
    } else if (!m_currentTrack.isEmpty()) {
        playTrack(m_currentTrack);
    }
}

void PlayerController::play() {
    if (m_casting) {
        if (m_currentTrack.isEmpty())
            return;
        // Set first, as a refused song clears it straight away.
        setPlaying(true);
        m_speakers->play();
        return;
    }
    if (!m_deferredSource.isEmpty()) {
        m_pauseExpected = false;
        openDeferredSource();
    }
    m_resumes = 0;
    if (m_player->playbackState() != QMediaPlayer::PlayingState)
        m_player->play();
}

void PlayerController::pause() {
    qInfo().noquote() << "[PLAYER] pause requested positionMs=" << m_player->position();
    if (m_casting) {
        m_speakers->pause();
        setPlaying(false);
        emit paused();
        return;
    }
    m_switchingTrack = false;
    if (m_fadeTimer->isActive())
        finishCrossfade();
    m_pauseExpected = true;
    m_player->pause();
}

void PlayerController::stop() {
    if (m_casting) {
        m_speakers->pause();
        setPlaying(false);
        return;
    }
    if (m_fadeTimer->isActive())
        finishCrossfade();
    m_switchingTrack = false;
    m_pauseExpected = true;
    m_player->stop();
    m_pipeline->clear(m_player->audioBufferOutput());
    // Stopping between two songs changes no player state, so it is reported here.
    setPlaying(false);
    m_pipeline->setPaused(true);
}

// Still playing while the next song starts, so the phone doesn't take the dock in between; cleared if none does, so
// nothing claims to play.
void PlayerController::skipUnplayable() {
    const quint64 loaded = m_tracksLoaded;
    const int skipped = m_skippedInARow + 1;
    if (skipped <= 10)
        emit trackUnplayable();
    // Set afterwards, as the next song started from that signal begins a new count.
    m_skippedInARow = skipped;
    if (m_tracksLoaded == loaded)
        setPlaying(false);
}

void PlayerController::setPlaying(bool playing) {
    if (!playing) {
        setAudioLevel(0.0);
        if (!m_spectrum.isEmpty()) {
            m_spectrum.fill(0.0);
            emit spectrumChanged();
        }
    }
    if (m_isPlaying == playing)
        return;
    m_isPlaying = playing;
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS | (playing ? ES_SYSTEM_REQUIRED : 0));
#endif
    emit isPlayingChanged();
}

void PlayerController::seek(qint64 positionMs) {
    if (m_casting) {
        m_speakers->seek(positionMs);
        m_position = positionMs;
        emit positionChanged();
        return;
    }
    // The backend drops a seek made while the file is still opening, so it is applied once loaded.
    if (!m_deferredSource.isEmpty() || m_player->mediaStatus() == QMediaPlayer::LoadingMedia) {
        m_pendingRestorePositionMs = positionMs;
        m_position = positionMs;
        emit positionChanged();
        return;
    }
    m_pendingRestorePositionMs = 0;
    m_pipeline->clear(m_player->audioBufferOutput());
    m_player->setPosition(positionMs);
}

void PlayerController::setWindowAlwaysOnTop(QQuickWindow *win, bool onTop) {
#ifdef _WIN32
    if (win) {
        HWND hwnd = reinterpret_cast<HWND>(win->winId());
        if (hwnd) {
            SetWindowPos(hwnd, onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
#else
    Q_UNUSED(win);
    Q_UNUSED(onTop);
#endif
}

void PlayerController::setSpeakers(SpeakerController *speakers) {
    m_speakers = speakers;
    connect(speakers, &SpeakerController::activeChanged, this, &PlayerController::followSpeakerChoice);
    connect(speakers, &SpeakerController::positionChanged, this, [this](qint64 positionMs, qint64 durationMs) {
        if (!m_casting)
            return;
        m_position = positionMs;
        if (positionMs > 0)
            m_skippedInARow = 0;
        emit positionChanged();
        if (durationMs > 0 && durationMs != m_duration) {
            m_duration = durationMs;
            emit durationChanged();
        }
    });
    connect(speakers, &SpeakerController::playingChanged, this, [this](bool playing) {
        if (m_casting)
            setPlaying(playing);
    });
    connect(speakers, &SpeakerController::ended, this, [this] {
        if (m_casting)
            emit trackEnded();
    });
    connect(speakers, &SpeakerController::songRefused, this, [this] {
        if (m_casting)
            skipUnplayable();
    });
    connect(speakers, &SpeakerController::lost, this, [this](qint64 positionMs) {
        if (!m_casting)
            return;
        m_position = positionMs;
        emit positionChanged();
        setPlaying(false);
        emit paused();
    });
}

// Choosing a speaker carries the song over at the same point, playing or paused as it was; choosing this computer
// brings it back the same way.
void PlayerController::followSpeakerChoice() {
    const qint64 positionMs = m_position;
    const bool playing = m_isPlaying;
    if (m_speakers->active()) {
        if (!m_casting) {
            if (m_fadeTimer->isActive())
                finishCrossfade();
            m_pauseExpected = true;
            m_player->pause();
            m_pipeline->setPaused(true);
            m_casting = true;
        }
        // Each speaker chosen, including a switch from another speaker, starts at this app's volume.
        m_speakers->setVolume(m_baseVolume * volumeLimit());
        if (!m_currentTrack.isEmpty())
            castTrack(m_currentTrack, positionMs, playing);
        return;
    }
    if (!m_casting)
        return;
    m_casting = false;
    if (m_currentTrack.isEmpty())
        return;
    restoreTrack(m_currentTrack, positionMs);
    setPlaying(false);
    if (playing)
        play();
}

bool PlayerController::castTrack(const QVariantMap &track, qint64 startMs, bool play) {
    const QUrl source = resolveMediaSource(track);
    if (!loadTrack(track))
        return false;
    // A new song (start -1) starts where its track-change handler sought to, such as a saved audiobook place.
    if (startMs < 0)
        startMs = m_position;
    m_position = startMs;
    emit positionChanged();
    if (!m_speakers->load(m_currentTrack, source, startMs, play)) {
        // A song the speaker can't play is skipped, as the queue moves on when a song ends. A speaker given up on has
        // already handed playback back here.
        if (m_casting) {
            // The speaker still has the last song, which mustn't keep playing under this one's name.
            m_speakers->pause();
            QTimer::singleShot(0, this, [this] {
                if (m_casting)
                    skipUnplayable();
            });
        }
        return true;
    }
    setPlaying(play);
    return true;
}

QUrl PlayerController::resolveMediaSource(const QVariantMap &track) const {
    const QString filePath = track.value("filePath").toString();
    const QString remoteId = track.value("remoteId").toString();
    if (!remoteId.isEmpty() && m_streaming) {
        return m_streaming->streamSourceFor(track.value("source").toString(), remoteId);
    }
    if (StreamingController::isRemotePath(filePath)) {
        return {};
    }
    const QUrl url(filePath);
    if (isNetworkStream(url)) {
        if (SettingsController::globalValue("network/offlineBlackout", false).toBool())
            return {};
        return url;
    }
    return QUrl::fromLocalFile(filePath);
}

PreviewPlayer::PreviewPlayer(const PlayerController *player, StreamingController *streaming, QObject *parent)
    : QObject(parent), m_playback(player), m_streaming(streaming), m_player(new QMediaPlayer(this)),
      m_output(new QAudioOutput(this)) {
    m_output->setVolume(0);
    m_player->setAudioOutput(m_output);
    // Stopping the song going out reports it loaded too, so only the one asked for counts.
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status != QMediaPlayer::LoadedMedia || !m_loading)
            return;
        m_loading = false;
        if (m_player->isSeekable())
            m_player->setPosition(m_player->duration() / 3);
        emit ready();
    });
    connect(player, &PlayerController::audioDeviceChanged, this,
            [this] { m_output->setDevice(m_playback->outputDevice()); });
}

float PreviewPlayer::volume() const {
    return m_volume;
}

void PreviewPlayer::setVolume(float volume) {
    if (qFuzzyCompare(m_volume, volume))
        return;
    m_volume = volume;
    m_output->setVolume(volume * PlayerController::volumeLimit());
    emit volumeChanged();
}

void PreviewPlayer::load(const QString &path) {
    m_loading = false;
    m_player->stop();
    m_output->setDevice(m_playback->outputDevice());
    QUrl source;
    if (StreamingController::isRemotePath(path)) {
        const qsizetype colon = path.indexOf(':');
        source = m_streaming->streamSourceFor(path.left(colon), path.mid(colon + 1), "preview");
    } else if (!path.isEmpty()) {
        source = QUrl::fromLocalFile(path);
    }
    m_loading = !source.isEmpty();
    m_player->setSource(source);
    if (m_path != path) {
        m_path = path;
        emit pathChanged();
    }
}

void PreviewPlayer::play() {
    m_player->play();
}

void PreviewPlayer::pause() {
    m_player->pause();
}

void PlayerController::setAudioLevel(qreal level) {
    if (qAbs(m_audioLevel - level) < 0.01)
        return;
    m_audioLevel = level;
    emit audioLevelChanged();
}

void PlayerController::updateCurrentTrackArtwork(const QString &artworkPath) {
    if (m_currentTrack.isEmpty())
        return;
    m_currentTrack.insert("artworkUrl", artworkPath);
    emit currentTrackChanged();
}

void PlayerController::updateCurrentTrackMetadata(const QVariantMap &track) {
    if (m_currentTrack.isEmpty() || track.value("filePath") != m_currentTrack.value("filePath"))
        return;
    m_currentTrack = track;
    setCurrentLyrics(track.value("lyrics").toString());
    emit currentTrackChanged();
}

void PlayerController::requestPlayback(const QVariantList &tracks, int startIndex) {
    emit playbackRequested(tracks, startIndex);
}
