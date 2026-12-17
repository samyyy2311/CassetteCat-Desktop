#pragma once

#include <QString>

#include <functional>

namespace MacNowPlaying {

struct Commands {
    std::function<void()> play;
    std::function<void()> pause;
    std::function<void()> togglePlayPause;
    std::function<void()> next;
    std::function<void()> previous;
    std::function<void(qint64 positionMs)> seek;
};

void initialize(Commands commands);
void shutdown();
void setTrack(const QString &title, const QString &artist, const QString &album, const QString &artworkPath);
void setPlaying(bool playing);
/// macOS advances it itself, so resend only after a seek or duration change.
void setTimeline(qint64 positionMs, qint64 durationMs);

} // namespace MacNowPlaying
