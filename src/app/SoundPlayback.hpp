#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "app/SoundSchedule.hpp"
#include "audio/AudioOutput.hpp"
#include "render/ImageInputs.hpp"
#include "render/ImageRenderer.hpp"


namespace app
{
class SoundPlayback
{
public:
    explicit SoundPlayback(bool deterministic);
    void publish(bool soundEnabled, render::ImageRenderer& renderer);
    void reset(render::ImageRenderer& renderer);
    [[nodiscard]] bool setPaused(bool playbackPaused);
    void service(render::ImageRenderer& renderer, const render::ImageFrame& frame, std::string& diagnostic);
    [[nodiscard]] bool consumeDeterministic(std::span<float> samples);
    [[nodiscard]] std::uint64_t getPlaybackCursor() const;
    [[nodiscard]] std::size_t getQueuedFrames() const;

private:
    std::unique_ptr<audio::AudioOutput> output;
    std::deque<SoundRange> pending;
    std::vector<SoundRange> queued;
    std::uint64_t nextSample = 0;
    bool deterministic = false;
    bool enabled = false;
    bool paused = false;
    bool started = false;
    bool failed = false;
};
} // namespace app
