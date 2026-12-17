#pragma once

#include <QCache>
#include <QElapsedTimer>
#include <QMediaPlayer>
#include <QDeadlineTimer>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>

class AudioPipeline;
class QAudioDecoder;
class QAudioDevice;
class QAudioOutput;
class QMediaDevices;
class QQuickWindow;
class QTimer;
class SpeakerController;
class StreamingController;

class PlayerController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap currentTrack READ currentTrack NOTIFY currentTrackChanged)
    Q_PROPERTY(QVariantMap audioFormat READ audioFormat NOTIFY audioFormatChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY isPlayingChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(QVariantList audioOutputs READ audioOutputs NOTIFY audioOutputsChanged)
    Q_PROPERTY(QString audioDeviceId READ audioDeviceId NOTIFY audioDeviceChanged)
    Q_PROPERTY(bool shuffleEnabled READ shuffleEnabled WRITE setShuffleEnabled NOTIFY shuffleEnabledChanged)
    Q_PROPERTY(qreal audioLevel READ audioLevel NOTIFY audioLevelChanged)
    Q_PROPERTY(bool audioMeterEnabled READ audioMeterEnabled WRITE setAudioMeterEnabled NOTIFY audioMeterEnabledChanged)
    /// Loudness in each frequency band from low to high, 0 to 1, while the spectrum is on; empty otherwise.
    Q_PROPERTY(QList<qreal> spectrum READ spectrum NOTIFY spectrumChanged)
    Q_PROPERTY(bool spectrumEnabled READ spectrumEnabled WRITE setSpectrumEnabled NOTIFY spectrumEnabledChanged)
    /// How loud the current local song is at evenly spaced points, from 0 to 1; empty until read or for a stream.
    Q_PROPERTY(QVariantList waveform READ waveform NOTIFY waveformChanged)
    Q_PROPERTY(bool waveformEnabled READ waveformEnabled WRITE setWaveformEnabled NOTIFY waveformEnabledChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString currentLyrics READ currentLyrics NOTIFY currentLyricsChanged)
    Q_PROPERTY(QString replayGainMode READ replayGainMode WRITE setReplayGainMode NOTIFY replayGainModeChanged)
    /// {enabled, mode, preset, preamp, bands, advanced}. The simple mode's bands are ten gains in dB from 31 Hz to
    /// 16 kHz, each from -12 to 12; the advanced mode is {preamp, filters}, each filter {type, hz, gain, q} with type
    /// "peak", "lowShelf" or "highShelf".
    Q_PROPERTY(QVariantMap equalizer READ equalizer NOTIFY equalizerChanged)
    /// Each audio output keeps its own equalizer; one used for the first time starts from the current settings.
    Q_PROPERTY(bool equalizerPerOutput READ equalizerPerOutput WRITE setEqualizerPerOutput NOTIFY equalizerChanged)
    /// How long the next track fades in over the end of the current one; 0 turns crossfade off.
    Q_PROPERTY(int crossfadeMs MEMBER m_crossfadeMs)

  public:
    explicit PlayerController(QObject *parent = nullptr, StreamingController *streaming = nullptr);
    ~PlayerController() override;
    static bool selfCheck();
    // How far the Volume Limit scales playback down, from 1 with no limit.
    static float volumeLimit();

    QVariantMap currentTrack() const;
    QVariantMap audioFormat() const {
        return m_audioFormat;
    }
    QString currentLyrics() const;
    bool isPlaying() const;
    bool shuffleEnabled() const;
    qreal audioLevel() const;
    bool audioMeterEnabled() const;
    void setAudioMeterEnabled(bool enabled);
    QList<qreal> spectrum() const {
        return m_spectrum;
    }
    bool spectrumEnabled() const {
        return m_spectrumEnabled;
    }
    void setSpectrumEnabled(bool enabled);
    QVariantList waveform() const {
        return m_waveform;
    }
    bool waveformEnabled() const {
        return m_waveformEnabled;
    }
    void setWaveformEnabled(bool enabled);
    qint64 position() const;
    qint64 duration() const;
    float volume() const;
    QVariantList audioOutputs() const;
    QString audioDeviceId() const;
    QAudioDevice outputDevice() const;
    QString error() const;
    QString replayGainMode() const;
    QVariantMap equalizer() const {
        return m_equalizer;
    }
    bool equalizerPerOutput() const;
    void setEqualizerPerOutput(bool enabled);

    Q_INVOKABLE QString getLyrics(const QString &filePath) const;
    Q_INVOKABLE void setCurrentLyrics(const QString &lyrics);
    Q_INVOKABLE void setShuffleEnabled(bool enabled);
    Q_INVOKABLE void toggleShuffle();
    Q_INVOKABLE void setVolume(float vol);
    Q_INVOKABLE void setReplayGainMode(const QString &mode);
    /// Applies and saves equalizer \p settings; missing or out-of-range values fall back to flat.
    Q_INVOKABLE void setEqualizer(const QVariantMap &settings);
    /// Reads the "Preamp: … / Filter 1: ON PK Fc … Hz Gain … dB Q …" text headphone correction sites publish, as the
    /// advanced mode's {preamp, filters}; empty when it holds no filters.
    Q_INVOKABLE static QVariantMap equalizerFromText(const QString &text);
    Q_INVOKABLE static QString equalizerText(const QVariantMap &advanced);
    /// The advanced settings' gain in dB, preamp included, at \p points frequencies spaced evenly in octaves from
    /// 20 Hz to 20 kHz.
    Q_INVOKABLE static QVariantList equalizerCurve(const QVariantMap &advanced, int points);
    /// The filters' largest boost anywhere the pipeline plays, before the preamp.
    Q_INVOKABLE static double equalizerPeakDb(const QVariantMap &advanced);
    Q_INVOKABLE void setAudioDevice(const QString &id);
    Q_INVOKABLE void restoreTrack(const QVariantMap &track, qint64 positionMs = 0);
    Q_INVOKABLE bool playTrack(const QVariantMap &track);
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(qint64 positionMs);
    Q_INVOKABLE void setWindowAlwaysOnTop(QQuickWindow *win, bool onTop);
    Q_INVOKABLE void updateCurrentTrackArtwork(const QString &artworkPath);
    Q_INVOKABLE void updateCurrentTrackMetadata(const QVariantMap &track);
    Q_INVOKABLE void requestPlayback(const QVariantList &tracks, int startIndex = 0);
    /// While \p speakers has one chosen, songs play there; position, pausing and song ends come back from it.
    void setSpeakers(SpeakerController *speakers);

  signals:
    void playbackRequested(const QVariantList &tracks, int startIndex);
    void currentTrackChanged();
    void audioFormatChanged();
    void currentLyricsChanged();
    void isPlayingChanged();
    /// Also sent when a song is paused before it started, which leaves isPlaying unchanged.
    void paused();
    void positionChanged();
    void durationChanged();
    void volumeChanged();
    void audioOutputsChanged();
    void audioDeviceChanged();
    void shuffleEnabledChanged();
    void audioLevelChanged();
    void audioMeterEnabledChanged();
    void spectrumChanged();
    void spectrumEnabledChanged();
    void waveformChanged();
    void waveformEnabledChanged();
    void errorChanged();
    void replayGainModeChanged();
    void equalizerChanged();
    void trackEnded();
    /// The speaker refused the current song before playing it, so the queue moves past it without Repeat Track.
    void trackUnplayable();
    void crossfadeReady();

  private:
    static bool checkSettings();
    static bool checkRestore();
    static bool checkPlayback();
    static QVariantList waveformBars(const QList<std::pair<qint64, float>> &meanSquares, qint64 lengthUs);

    // Local files resolve to file URLs; remote tracks resolve to an
    // authenticated stream URL built in C++ so secrets never reach QML.
    QUrl resolveMediaSource(const QVariantMap &track) const;
    bool loadTrack(const QVariantMap &track);
    void readTrackDetails(const QString &filePath);
    void openDeferredSource();
    void setAudioLevel(qreal level);
    void setPlaying(bool playing);
    void skipUnplayable();
    void applyEffectiveVolume();
    void applyAudioDevice();
    float effectiveVolume() const;
    /// Wires \p player's signals; only the current player's signals are acted on.
    void connectPlayer(QMediaPlayer *player);
    void onPlaybackStateChanged(QMediaPlayer::PlaybackState state);
    void followPlaybackState(bool playing, bool naturalEnd);
    void resumeIfUnexpected(QMediaPlayer::PlaybackState state, bool wasPlaying);
    void resumeStopped();
    void onMediaStatusChanged(QMediaPlayer::MediaStatus status);
    void onPlayerError(const QString &message);
    void onPlayerPosition(qint64 pos);
    void finishCrossfade();
    void loadWaveform();
    void useOutputEqualizer();
    void setWaveform(const QVariantList &waveform);
    bool castTrack(const QVariantMap &track, qint64 startMs, bool play);
    void followSpeakerChoice();

    AudioPipeline *m_pipeline = nullptr;
    QMediaDevices *m_mediaDevices = nullptr;
    // Empty follows the system default.
    QByteArray m_chosenDeviceId;
    bool m_meterEnabled = false;
    bool m_spectrumEnabled = false;
    QList<qreal> m_spectrum;
    QVariantMap m_equalizer;
    QMediaPlayer *m_player = nullptr;
    StreamingController *m_streaming = nullptr;
    QVariantMap m_currentTrack;
    quint64 m_tracksLoaded = 0;
    // Times this song was resumed after stopping on its own, forgotten once it has played for a minute since.
    int m_resumes = 0;
    QDeadlineTimer m_lastResume;
    // Songs skipped since one last played, so a queue where nothing plays isn't gone through forever.
    int m_skippedInARow = 0;
    QVariantMap m_audioFormat;
    QString m_currentLyrics;
    bool m_isPlaying = false;
    bool m_shuffleEnabled = false;
    qreal m_audioLevel = 0.0;
    qint64 m_position = 0;
    qint64 m_duration = 0;
    qint64 m_pendingRestorePositionMs = 0;
    QUrl m_deferredSource;
    QString m_error;
    bool m_pauseExpected = false;
    // Set while a playing player stops to open the next song, so the switch never shows as a pause.
    bool m_switchingTrack = false;
    QString m_replayGainMode = QStringLiteral("off");
    float m_currentReplayGainDb = 0.0f;
    float m_baseVolume = 1.0f;
    QMediaPlayer *m_fadingPlayer = nullptr;
    QTimer *m_fadeTimer = nullptr;
    QElapsedTimer m_fadeClock;
    int m_crossfadeMs = 0;
    int m_activeFadeMs = 0;
    bool m_crossfadeReady = false;
    float m_fadingGain = 1.0f;
    float m_fadeIn = 1.0f;
    bool m_waveformEnabled = false;
    QString m_waveformPath;
    QVariantList m_waveform;
    QAudioDecoder *m_waveformDecoder = nullptr;
    // Each decoded buffer's end time and mean square.
    QList<std::pair<qint64, float>> m_waveformLoudness;
    QCache<QString, QVariantList> m_waveforms{48};
    SpeakerController *m_speakers = nullptr;
    bool m_casting = false;
};

// Plays a song from a third of the way in for the Listening Record's cards, apart from the queue and the listening
// log. Songs are given by path, as a server song's address carries the server's credentials and stays here.
class PreviewPlayer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged)

  public:
    // Plays through the output  player does, the one picked in Settings or the default while it's unplugged.
    PreviewPlayer(const PlayerController *player, StreamingController *streaming, QObject *parent = nullptr);

    QString path() const {
        return m_path;
    }
    float volume() const;
    void setVolume(float volume);

    // An empty path stops it; ready() follows once a song can play.
    Q_INVOKABLE void load(const QString &path);
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();

  signals:
    void pathChanged();
    void volumeChanged();
    void ready();

  private:
    friend class PlayerController;
    const PlayerController *m_playback;
    StreamingController *m_streaming;
    QMediaPlayer *m_player;
    QAudioOutput *m_output;
    QString m_path;
    float m_volume = 0;
    bool m_loading = false;
};
