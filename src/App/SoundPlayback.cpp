#include <algorithm>
#include <limits>
#include <span>

#include "Audio/AudioConfig.hpp"

#include "SoundPlayback.hpp"


namespace Ftoy::App
{
SoundPlayback::SoundPlayback(const bool deterministic) : deterministic(deterministic)
{
}

void SoundPlayback::publish(const bool soundEnabled, Render::ImageRenderer& renderer)
{
    if (enabled == soundEnabled)
        return;
    enabled = false;
    reset(renderer);
    enabled = soundEnabled;
    if (soundEnabled)
    {
        output = std::make_unique<Audio::AudioOutput>();
        output->setMuted(muted);
    }
}

void SoundPlayback::reset(Render::ImageRenderer& renderer)
{
    renderer.resetSound();
    output.reset();
    pending.clear();
    queued.clear();
    nextSample = 0;
    started = false;
    failed = false;
    if (enabled)
    {
        output = std::make_unique<Audio::AudioOutput>();
        output->setMuted(muted);
    }
}

void SoundPlayback::setMuted(const bool muted)
{
    this->muted = muted;
    if (output)
        output->setMuted(muted);
}

bool SoundPlayback::getMuted() const
{
    return muted;
}

bool SoundPlayback::setPaused(const bool playbackPaused)
{
    paused = playbackPaused;
    if (!output || !started)
        return !failed;
    if (playbackPaused)
    {
        if (!output->pause())
            failed = true;
    }
    else if (!output->resume())
        failed = true;
    return !failed;
}

void SoundPlayback::service(Render::ImageRenderer& renderer, const Render::ImageFrame& frame, std::string& diagnostic)
{
    if (failed)
    {
        if (diagnostic.empty())
            diagnostic = "Cannot continue Sound playback";
        return;
    }
    const auto cursor = output ? output->getPlaybackCursor() : 0;
    auto block = Render::SoundBlock {};
    auto error = std::string {};
    while (renderer.pollSound(block, error))
    {
        if (pending.empty() || !output)
        {
            failed = true;
            diagnostic = "Unexpected Sound readback";
            return;
        }
        pending.pop_front();
        const auto end = block.firstSample + static_cast<std::uint64_t>(block.frameCount);
        const auto first = std::max(cursor, block.firstSample);
        if (first >= end)
            continue;
        const auto offset = static_cast<std::size_t>(first - block.firstSample);
        const auto count = static_cast<std::size_t>(end - first);
        const auto samples = std::span(block.samples).subspan(
            offset * Audio::channelCount, count * Audio::channelCount);
        if (output->enqueue(first, samples) != count)
        {
            failed = true;
            diagnostic = "Sound queue reservation failed";
            return;
        }
        queued.emplace_back(SoundRange { first, end });
    }
    if (!error.empty())
    {
        failed = true;
        diagnostic = error;
        return;
    }
    if (!enabled || !output)
        return;
    if (renderer.getSoundUsableSlots() == 0)
    {
        failed = true;
        diagnostic = "Sound readback resources unavailable";
        return;
    }
    std::erase_if(queued, [cursor](const auto& range) { return range.end <= cursor; });
    if (!started && !paused && output->getQueuedFrames() >= Audio::targetQueuedFrames)
    {
        if (deterministic)
        {
            output->startDeterministic();
            started = true;
        }
        else
            started = output->startDevice();
        if (!started)
        {
            failed = true;
            diagnostic = "Cannot start audio output";
            return;
        }
    }
    if (paused)
        return;
    auto ranges = queued;
    ranges.insert(ranges.end(), pending.begin(), pending.end());
    const auto plan = planSound(
        cursor, nextSample, ranges, output->getQueuedFrames(), renderer.getSoundOccupiedSlots());
    auto first = plan.firstSample;
    for (std::size_t i = 0; i < plan.blockCount; ++i)
    {
        if (!renderer.submitSound(first, frame, error))
        {
            if (!error.empty())
            {
                failed = true;
                diagnostic = error;
            }
            return;
        }
        pending.emplace_back(SoundRange { first, first + Audio::framesPerBlock });
        first += Audio::framesPerBlock;
        nextSample = first;
    }
    if (plan.blockCount == 0 && plan.firstSample >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()) - Audio::framesPerBlock + 1 &&
        ranges.empty())
    {
        failed = true;
        diagnostic = "Sound sample index exceeds GLSL int range";
    }
}

bool SoundPlayback::consumeDeterministic(const std::span<float> samples)
{
    if (!deterministic || !started || !output)
        return false;
    output->consumeDeterministic(samples);
    return true;
}

std::uint64_t SoundPlayback::getPlaybackCursor() const
{
    return output ? output->getPlaybackCursor() : 0;
}

std::size_t SoundPlayback::getQueuedFrames() const
{
    return output ? output->getQueuedFrames() : 0;
}
} // namespace Ftoy::App
