#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "App/SoundSchedule.hpp"
#include "Audio/AudioOutput.hpp"
#include "Render/ImageInputs.hpp"
#include "Render/ImageRenderer.hpp"


namespace Ftoy::App
{
class SoundPlayback
{
public:
    explicit SoundPlayback(bool deterministic);
    void publish(bool soundEnabled, Render::ImageRenderer& renderer);
    void reset(Render::ImageRenderer& renderer);
    void setMuted(bool);
    [[nodiscard]] bool getMuted() const;
    [[nodiscard]] bool setPaused(bool playbackPaused);
    void service(Render::ImageRenderer& renderer, const Render::ImageFrame& frame, std::string& diagnostic);
    [[nodiscard]] bool consumeDeterministic(std::span<float> samples) const;
    [[nodiscard]] std::uint64_t getPlaybackCursor() const;
    [[nodiscard]] std::size_t getQueuedFrames() const;

private:
    std::unique_ptr<Audio::AudioOutput> output;
    std::deque<SoundRange> pending;
    std::vector<SoundRange> queued;
    std::uint64_t nextSample = 0;
    bool deterministic = false;
    bool enabled = false;
    bool paused = false;
    bool muted = false;
    bool started = false;
    bool failed = false;
};
} // namespace Ftoy::App
