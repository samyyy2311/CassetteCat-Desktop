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

/// Each player decodes into its own short queue, so the next song starts under the last one's tail. Has its own thread.
class AudioPipeline final : public QObject {
    Q_OBJECT

  public:
    static constexpr int kBandCount = 10;
    /// The ten AutoEq bands.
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
    /// Stops at once instead of playing out the queue.
    void setPaused(bool paused);

    /// Uses the first kMaxFilters.
    void setEqualizer(bool enabled, const std::vector<Filter> &filters, float preampDb);
    /// How much \p filters change a tone at \p hz, in dB.
    static double responseDb(const std::vector<Filter> &filters, double hz);

    /// Before gain.
    void setMeteredSource(QAudioBufferOutput *source);

    static constexpr int kSpectrumBands = 32;
    /// Up to 30 times a second.
    void setSpectrumEnabled(bool enabled);
    /// 0 silence to 1 full scale, over the last kSpectrumSize mono samples.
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
    /// From the Audio EQ Cookbook.
    static Biquad biquadFor(const Filter &filter);
    struct Source {
        QAudioBufferOutput *output = nullptr;
        std::deque<float> samples;
        float gain = 1.0f;
        // So the queue never starts empty.
        bool primed = false;
        // Mixed while waiting with nothing new: a sound shorter than the priming has ended.
        qint64 waitedFrames = 0;
    };

    void append(QAudioBufferOutput *output, const QAudioBuffer &buffer);
    void restartSink();
    /// Runs on the audio thread.
    void openSink(const QAudioDevice &device, bool paused);
    /// The mutex must be held.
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
    // The device is created, fed and destroyed here.
    QObject m_audioContext;
    QAudioSink *m_sink = nullptr;
    // Audio thread only.
    int m_reopenAttempts = 0;
    Feed *m_feed = nullptr;
};
