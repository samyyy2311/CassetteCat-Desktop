#pragma once

#include <QAudioDevice>
#include <QAudioFormat>
#include <QMutex>
#include <QObject>
#include <QThread>

#include <QElapsedTimer>

#include <array>
#include <atomic>
#include <deque>
#include <vector>

class QAudioBuffer;
class QAudioBufferOutput;
class QAudioSink;

/// Mixes the media players' decoded audio, applies the equalizer and volume, and plays it on one audio device.
/// Each player decodes in real time into its own short queue here, so the next song can start while the previous
/// one's last samples are still playing, which removes the gap between tracks. The device is fed from its own
/// thread, so a busy interface can't leave it without audio.
class AudioPipeline final : public QObject {
    Q_OBJECT

  public:
    static constexpr int kBandCount = 10;
    /// Centre frequencies of the graphic equalizer, the same ten bands AutoEq profiles use.
    static constexpr std::array<int, kBandCount> kBandHz = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    static constexpr int kMaxFilters = 10;
    enum class FilterType { Peak, LowShelf, HighShelf };
    struct Filter {
        FilterType type = FilterType::Peak;
        double hz = 1000;
        double gainDb = 0;
        double q = 1.41;
    };

    explicit AudioPipeline(QObject *parent = nullptr);
    ~AudioPipeline() override;

    static QAudioFormat format();
    QAudioBufferOutput *addSource();
    void setGain(QAudioBufferOutput *source, float gain);
    void clear(QAudioBufferOutput *source);

    void setDevice(const QAudioDevice &device);
    QAudioDevice device() const;
    /// Pausing stops the device at once instead of letting queued audio play out.
    void setPaused(bool paused);

    /// Uses the first kMaxFilters of \p filters.
    void setEqualizer(bool enabled, const std::vector<Filter> &filters, float preampDb);
    /// How much \p filters change a tone at \p hz, in dB.
    static double responseDb(const std::vector<Filter> &filters, double hz);

    /// Reports the RMS level of each buffer \p source delivers, before gain, as it arrives.
    void setMeteredSource(QAudioBufferOutput *source);

    static constexpr int kSpectrumBands = 32;
    /// Also reports the metered source's loudness in each of kSpectrumBands frequency bands, up to 30 times a second.
    void setSpectrumEnabled(bool enabled);
    /// Each band's loudness, 0 for silence to 1 for full scale, of the last kSpectrumSize mono samples.
    static std::array<float, kSpectrumBands> spectrumOf(const float *mono);
    static constexpr int kSpectrumSize = 2048;

    static bool selfCheck();

  signals:
    void levelReceived(double rms);
    void spectrumReceived(const QList<float> &bands);

  private:
    class Feed;
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<float, 2> z1{}, z2{};
        float process(float x, int channel);
    };
    /// The Audio EQ Cookbook's filter for \p filter.
    static Biquad biquadFor(const Filter &filter);
    struct Source {
        QAudioBufferOutput *output = nullptr;
        std::deque<float> samples;
        float gain = 1.0f;
        // Waits for a little audio before mixing in, so the queue never starts out empty.
        bool primed = false;
    };

    void append(QAudioBufferOutput *output, const QAudioBuffer &buffer);
    void restartSink();
    /// Runs on the audio thread.
    void openSink(const QAudioDevice &device, bool paused);
    /// Mixes \p frames frames into \p out; the mutex must be held.
    void mix(float *out, qint64 frames);

    mutable QMutex m_mutex;
    std::vector<Source> m_sources;
    std::array<Biquad, kMaxFilters> m_filters;
    int m_filterCount = 0;
    float m_preamp = 1.0f;
    bool m_equalizerOn = false;
    QAudioBufferOutput *m_metered = nullptr;
    std::atomic<bool> m_spectrumOn = false;
    QMutex m_spectrumMutex;
    std::deque<float> m_spectrumSamples;
    QElapsedTimer m_spectrumClock;
    QAudioDevice m_device;
    bool m_paused = true;
    QThread m_audioThread;
    // Lives on the audio thread, where the device is created, fed and destroyed.
    QObject m_audioContext;
    QAudioSink *m_sink = nullptr;
    // Only used on the audio thread.
    int m_reopenAttempts = 0;
    Feed *m_feed = nullptr;
};
