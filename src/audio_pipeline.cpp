#include "audio_pipeline.h"

#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioSink>
#include <QDebug>
#include <QMediaDevices>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>
#include <numbers>

namespace {
constexpr int kRate = 48000;
constexpr int kChannels = 2;
// Audio queued before a source joins the mix; covers opening the next song so tracks run on without a gap.
constexpr qint64 kPrimeFrames = kRate * 3 / 20;
// Players run on the system clock and the device on its own; more than this queued means the device is
// slower, so a frame is dropped now and then to stay in step.
constexpr qint64 kMaxQueuedFrames = kRate / 2;
// Without a working device nothing is played, so queues are capped instead of growing.
constexpr qint64 kMaxBufferedFrames = kRate * 2;
// The output device's own buffer. Windows' audio engine can briefly fall behind, such as while the system volume
// changes on Bluetooth headphones, and a short buffer then runs dry and crackles.
constexpr qint64 kBufferUs = 200'000;

void fft(std::vector<std::complex<float>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<float> step = std::polar(1.0f, float(-2 * std::numbers::pi / double(len)));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w = 1;
            for (size_t k = 0; k < len / 2; ++k, w *= step) {
                const std::complex<float> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}
} // namespace

// The device reads its source on the thread the source lives on, so the mix is read through this device, which
// lives on the audio thread.
class AudioPipeline::Feed final : public QIODevice {
  public:
    explicit Feed(AudioPipeline *pipeline) : m_pipeline(pipeline) {
        open(QIODevice::ReadOnly);
    }

  protected:
    qint64 readData(char *data, qint64 maxSize) override {
        const qint64 frames = maxSize / qint64(sizeof(float) * kChannels);
        QMutexLocker lock(&m_pipeline->m_mutex);
        m_pipeline->mix(reinterpret_cast<float *>(data), frames);
        return frames * qint64(sizeof(float) * kChannels);
    }
    qint64 writeData(const char *, qint64) override {
        return -1;
    }
    qint64 bytesAvailable() const override {
        return format().bytesForDuration(kBufferUs) + QIODevice::bytesAvailable();
    }

  private:
    AudioPipeline *m_pipeline;
};

float AudioPipeline::Biquad::process(float x, int channel) {
    const float y = b0 * x + z1[channel];
    z1[channel] = b1 * x - a1 * y + z2[channel];
    z2[channel] = b2 * x - a2 * y;
    return y;
}

AudioPipeline::AudioPipeline(QObject *parent) : QObject(parent), m_device(QMediaDevices::defaultAudioOutput()) {
    m_audioThread.setObjectName("Audio output");
    m_audioContext.moveToThread(&m_audioThread);
    m_audioThread.start(QThread::TimeCriticalPriority);
    restartSink();
}

AudioPipeline::~AudioPipeline() {
    QMetaObject::invokeMethod(
        &m_audioContext,
        [this] {
            delete m_sink;
            delete m_feed;
            m_sink = nullptr;
            m_feed = nullptr;
        },
        Qt::BlockingQueuedConnection);
    m_audioThread.quit();
    m_audioThread.wait();
}

QAudioFormat AudioPipeline::format() {
    QAudioFormat format;
    format.setSampleRate(kRate);
    format.setChannelCount(kChannels);
    format.setSampleFormat(QAudioFormat::Float);
    return format;
}

QAudioBufferOutput *AudioPipeline::addSource() {
    auto *output = new QAudioBufferOutput(format(), this);
    {
        QMutexLocker lock(&m_mutex);
        m_sources.push_back({output});
    }
    // Straight from the decoder's thread: queued through the interface thread, audio waited while a page was built
    // and the output ran dry, so the song stuttered.
    connect(
        output, &QAudioBufferOutput::audioBufferReceived, this,
        [this, output](const QAudioBuffer &buffer) { append(output, buffer); }, Qt::DirectConnection);
    return output;
}

void AudioPipeline::setGain(QAudioBufferOutput *source, float gain) {
    QMutexLocker lock(&m_mutex);
    for (Source &s : m_sources)
        if (s.output == source)
            s.gain = gain;
}

void AudioPipeline::clear(QAudioBufferOutput *source) {
    QMutexLocker lock(&m_mutex);
    for (Source &s : m_sources) {
        if (s.output == source) {
            s.samples.clear();
            s.primed = false;
        }
    }
}

void AudioPipeline::append(QAudioBufferOutput *output, const QAudioBuffer &buffer) {
    if (buffer.format() != format())
        return;
    const float *data = buffer.constData<float>();
    const qint64 count = qint64(buffer.frameCount()) * kChannels;
    QMutexLocker lock(&m_mutex);
    // The level goes out after unlocking, so the meter's interface updates never hold up the audio thread.
    const bool metered = output == m_metered;
    for (Source &s : m_sources) {
        if (s.output != output)
            continue;
        // One sample that isn't a number would stay in the equalizer's filters and silence everything after it.
        std::transform(data, data + count, std::back_inserter(s.samples),
                       [](float sample) { return std::isfinite(sample) ? sample : 0.0f; });
        const qint64 excess = qint64(s.samples.size()) - kMaxBufferedFrames * kChannels;
        if (excess > 0)
            s.samples.erase(s.samples.begin(), s.samples.begin() + excess);
        if (qint64(s.samples.size()) >= kPrimeFrames * kChannels)
            s.primed = true;
    }
    lock.unlock();
    if (metered && count > 0) {
        double sum = 0;
        for (qint64 i = 0; i < count; ++i)
            sum += double(data[i]) * data[i];
        emit levelReceived(std::sqrt(sum / double(count)));
    }
    if (metered && m_spectrumOn) {
        // Two players' threads can both get here as the metered player changes over at a crossfade.
        QMutexLocker spectrumLock(&m_spectrumMutex);
        for (qint64 i = 0; i + 1 < count; i += kChannels)
            m_spectrumSamples.push_back((data[i] + data[i + 1]) / 2);
        while (m_spectrumSamples.size() > size_t(kSpectrumSize))
            m_spectrumSamples.pop_front();
        if (m_spectrumSamples.size() == size_t(kSpectrumSize) &&
            (!m_spectrumClock.isValid() || m_spectrumClock.elapsed() >= 33)) {
            m_spectrumClock.start();
            const std::vector<float> mono(m_spectrumSamples.begin(), m_spectrumSamples.end());
            const auto bands = spectrumOf(mono.data());
            emit spectrumReceived(QList<float>(bands.begin(), bands.end()));
        }
    }
}

void AudioPipeline::setSpectrumEnabled(bool enabled) {
    m_spectrumOn = enabled;
}

std::array<float, AudioPipeline::kSpectrumBands> AudioPipeline::spectrumOf(const float *mono) {
    std::vector<std::complex<float>> bins(kSpectrumSize);
    float windowSum = 0;
    for (int i = 0; i < kSpectrumSize; ++i) {
        const float hann = 0.5f - 0.5f * float(std::cos(2 * std::numbers::pi * i / (kSpectrumSize - 1)));
        bins[i] = mono[i] * hann;
        windowSum += hann;
    }
    fft(bins);
    // Bands widen with frequency, as hearing does, from 40 Hz to 16 kHz.
    constexpr double low = 40, high = 16000;
    std::array<float, kSpectrumBands> bands{};
    for (int band = 0; band < kSpectrumBands; ++band) {
        const double from = low * std::pow(high / low, double(band) / kSpectrumBands);
        const double to = low * std::pow(high / low, double(band + 1) / kSpectrumBands);
        const int first = std::max(1, int(from * kSpectrumSize / kRate));
        const int last = std::max(first, int(to * kSpectrumSize / kRate));
        float peak = 0;
        for (int bin = first; bin <= last; ++bin)
            peak = std::max(peak, std::abs(bins[bin]));
        // A full-scale sine reads 0 dB; the bars span the 60 dB below that. Music carries less energy the higher
        // it goes, so the scale tilts up 3 dB an octave around 1 kHz to keep the high bands from sitting empty.
        const double centre = std::sqrt(from * to);
        const float db = 20 * std::log10(std::max(1e-9f, 2 * peak / windowSum)) + float(3 * std::log2(centre / 1000));
        bands[band] = std::clamp((db + 60) / 60, 0.0f, 1.0f);
    }
    return bands;
}

void AudioPipeline::setMeteredSource(QAudioBufferOutput *source) {
    QMutexLocker lock(&m_mutex);
    m_metered = source;
}

void AudioPipeline::setDevice(const QAudioDevice &device) {
    if (device.id() == m_device.id())
        return;
    m_device = device;
    restartSink();
}

QAudioDevice AudioPipeline::device() const {
    return m_device;
}

void AudioPipeline::restartSink() {
    QMetaObject::invokeMethod(
        &m_audioContext, [this, device = m_device, paused = m_paused] { openSink(device, paused); },
        Qt::BlockingQueuedConnection);
}

void AudioPipeline::openSink(const QAudioDevice &device, bool paused) {
    delete m_sink;
    if (!m_feed)
        m_feed = new Feed(this);
    m_sink = new QAudioSink(device, format());
    m_sink->setBufferSize(format().bytesForDuration(kBufferUs));
    connect(m_sink, &QAudioSink::stateChanged, m_sink, [this, sink = m_sink](QAudio::State state) {
        if (state == QAudio::ActiveState)
            m_reopenAttempts = 0;
        if (sink->error() == QAudio::NoError)
            return;
        qWarning().noquote() << "[AUDIO] output state=" << state << "error=" << sink->error();
        // A device can stop without going away, such as when the sound service restarts.
        if (state != QAudio::StoppedState || ++m_reopenAttempts > 5)
            return;
        QTimer::singleShot(1000, sink, [this, sink] {
            if (sink->state() == QAudio::StoppedState)
                QMetaObject::invokeMethod(this, [this] {
                    if (!m_paused)
                        restartSink();
                });
        });
    });
    m_sink->start(m_feed);
    if (paused)
        m_sink->suspend();
}

void AudioPipeline::setPaused(bool paused) {
    if (paused == m_paused)
        return;
    m_paused = paused;
    QMetaObject::invokeMethod(&m_audioContext, [this, paused, device = m_device] {
        if (paused) {
            m_sink->suspend();
        } else if (m_sink->state() == QAudio::StoppedState) {
            // A device lost while paused, such as headphones that moved to the phone, leaves the output stopped,
            // and resuming it would play nothing.
            qWarning() << "[AUDIO] output had stopped; reopening it";
            openSink(device, false);
        } else {
            m_sink->resume();
        }
    });
}

AudioPipeline::Biquad AudioPipeline::biquadFor(const Filter &filter) {
    const double a = std::pow(10.0, filter.gainDb / 40.0);
    const double w = 2 * std::numbers::pi * std::clamp(filter.hz, 10.0, kRate / 2.0 - 1000) / kRate;
    const double cosW = std::cos(w);
    const double alpha = std::sin(w) / (2 * filter.q);
    double b0, b1, b2, a0, a1, a2;
    if (filter.type == FilterType::Peak) {
        b0 = 1 + alpha * a;
        b1 = -2 * cosW;
        b2 = 1 - alpha * a;
        a0 = 1 + alpha / a;
        a1 = -2 * cosW;
        a2 = 1 - alpha / a;
    } else {
        const double shelf = 2 * std::sqrt(a) * alpha;
        const double sign = filter.type == FilterType::LowShelf ? 1 : -1;
        b0 = a * ((a + 1) - sign * (a - 1) * cosW + shelf);
        b1 = sign * 2 * a * ((a - 1) - sign * (a + 1) * cosW);
        b2 = a * ((a + 1) - sign * (a - 1) * cosW - shelf);
        a0 = (a + 1) + sign * (a - 1) * cosW + shelf;
        a1 = -sign * 2 * ((a - 1) + sign * (a + 1) * cosW);
        a2 = (a + 1) + sign * (a - 1) * cosW - shelf;
    }
    Biquad biquad;
    biquad.b0 = float(b0 / a0);
    biquad.b1 = float(b1 / a0);
    biquad.b2 = float(b2 / a0);
    biquad.a1 = float(a1 / a0);
    biquad.a2 = float(a2 / a0);
    return biquad;
}

double AudioPipeline::responseDb(const std::vector<Filter> &filters, double hz) {
    const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * hz / kRate);
    double db = 0;
    for (const Filter &filter : filters) {
        const Biquad f = biquadFor(filter);
        const std::complex<double> h =
            (double(f.b0) + double(f.b1) * z + double(f.b2) * z * z) / (1.0 + double(f.a1) * z + double(f.a2) * z * z);
        db += 20 * std::log10(std::abs(h));
    }
    return db;
}

void AudioPipeline::setEqualizer(bool enabled, const std::vector<Filter> &filters, float preampDb) {
    std::array<Biquad, kMaxFilters> biquads;
    const int count = std::min<int>(int(filters.size()), kMaxFilters);
    for (int i = 0; i < count; ++i)
        biquads[i] = biquadFor(filters[i]);
    QMutexLocker lock(&m_mutex);
    // Keeping the filter state avoids a click when the curve changes while playing.
    for (int i = 0; i < count; ++i) {
        biquads[i].z1 = m_filters[i].z1;
        biquads[i].z2 = m_filters[i].z2;
    }
    m_filters = biquads;
    m_filterCount = count;
    m_preamp = float(std::pow(10.0, preampDb / 20.0));
    m_equalizerOn = enabled;
}

void AudioPipeline::mix(float *out, qint64 frames) {
    std::fill(out, out + frames * kChannels, 0.0f);
    for (Source &s : m_sources) {
        if (!s.primed)
            continue;
        if (qint64(s.samples.size()) > kMaxQueuedFrames * kChannels)
            s.samples.erase(s.samples.begin(), s.samples.begin() + kChannels);
        const qint64 available = std::min<qint64>(frames * kChannels, s.samples.size());
        for (qint64 i = 0; i < available; ++i)
            out[i] += s.samples[i] * s.gain;
        s.samples.erase(s.samples.begin(), s.samples.begin() + available);
    }
    for (qint64 f = 0; f < frames; ++f) {
        for (int c = 0; c < kChannels; ++c) {
            float &sample = out[f * kChannels + c];
            if (m_equalizerOn) {
                sample *= m_preamp;
                for (int i = 0; i < m_filterCount; ++i)
                    sample = m_filters[i].process(sample, c);
            }
            sample = std::clamp(sample, -1.0f, 1.0f);
        }
    }
}

bool AudioPipeline::selfCheck() {
    AudioPipeline pipeline;
    QAudioBufferOutput *a = pipeline.addSource();
    QAudioBufferOutput *b = pipeline.addSource();
    const auto feed = [&](QAudioBufferOutput *source, float value, qint64 frames) {
        QAudioBuffer buffer(int(frames), format());
        std::fill(buffer.data<float>(), buffer.data<float>() + frames * kChannels, value);
        pipeline.append(source, buffer);
    };
    std::vector<float> out(64 * kChannels);
    const auto mixOnce = [&] {
        QMutexLocker lock(&pipeline.m_mutex);
        pipeline.mix(out.data(), 64);
        return out[0];
    };

    feed(a, 0.5f, kPrimeFrames / 2);
    const bool waitsForPrime = mixOnce() == 0.0f;
    feed(a, 0.5f, kPrimeFrames);
    pipeline.setGain(a, 0.5f);
    const bool appliesGain = std::abs(mixOnce() - 0.25f) < 1e-6f;
    feed(b, 0.2f, kPrimeFrames);
    const bool mixesSources = std::abs(mixOnce() - 0.45f) < 1e-6f;
    pipeline.clear(b);
    const bool clears = std::abs(mixOnce() - 0.25f) < 1e-6f;

    // A flat equalizer leaves a 1 kHz tone alone; +12 dB at 1 kHz roughly quadruples it.
    const auto toneGain = [&](float bandDb) {
        pipeline.setEqualizer(true, {Filter{FilterType::Peak, 1000, bandDb, 1.41}}, 0.0f);
        pipeline.clear(a);
        pipeline.clear(b);
        pipeline.setGain(a, 0.05f);
        QAudioBuffer tone(kRate, format());
        float *samples = tone.data<float>();
        for (int f = 0; f < kRate; ++f)
            samples[f * 2] = samples[f * 2 + 1] = float(std::sin(2 * std::numbers::pi * 1000 * f / kRate));
        pipeline.append(a, tone);
        std::vector<float> mixed(size_t(kRate) * kChannels);
        QMutexLocker lock(&pipeline.m_mutex);
        pipeline.mix(mixed.data(), kRate);
        const float peak = *std::max_element(mixed.begin() + kRate, mixed.end());
        return peak / 0.05f;
    };
    const bool flatIsUnity = std::abs(toneGain(0.0f) - 1.0f) < 0.02f;
    const bool boostsBand = std::abs(toneGain(12.0f) - 3.98f) < 0.2f;

    // A full-scale 1 kHz tone fills the band holding 1 kHz and leaves the lowest and highest bands near empty.
    std::vector<float> sine(kSpectrumSize);
    for (int i = 0; i < kSpectrumSize; ++i)
        sine[i] = float(std::sin(2 * std::numbers::pi * 1000 * i / kRate));
    const auto spectrum = spectrumOf(sine.data());
    const int toneBand = int(std::log(1000.0 / 40) / std::log(16000.0 / 40) * kSpectrumBands);
    const bool findsTone = spectrum[toneBand] > 0.95f && spectrum.front() < 0.2f && spectrum.back() < 0.2f;
    // A peak gives its gain at its frequency; shelves give theirs at the far end and nothing at the other.
    const bool peakResponse = std::abs(responseDb({Filter{FilterType::Peak, 1000, 6, 1}}, 1000) - 6) < 0.05;
    const std::vector<Filter> shelves{{FilterType::LowShelf, 100, 5, 0.71}, {FilterType::HighShelf, 8000, -4, 0.71}};
    const bool shelfResponse = std::abs(responseDb(shelves, 20) - 5) < 0.2 &&
                               std::abs(responseDb(shelves, 20000) + 4) < 0.5 &&
                               std::abs(responseDb(shelves, 1000)) < 0.5;
    return waitsForPrime && appliesGain && mixesSources && clears && flatIsUnity && boostsBand && findsTone &&
           peakResponse && shelfResponse;
}
