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
/// Stops answering the media keys.
void shutdown();
void setTrack(const QString &title, const QString &artist, const QString &album, const QString &artworkPath);
void setPlaying(bool playing);
/// Reports the position; macOS advances it on its own, so it is only resent after a seek or a duration change.
void setTimeline(qint64 positionMs, qint64 durationMs);

} // namespace MacNowPlaying
