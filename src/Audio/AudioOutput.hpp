#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>


namespace Ftoy::Audio
{
// Main-thread producer and controls; the device callback is the sole consumer.
class AudioOutput
{
public:
    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // Initialisation is lazy. A failed device is not retried by this instance.
    [[nodiscard]] bool startDevice();
    void startDeterministic();
    [[nodiscard]] bool resume();
    [[nodiscard]] bool pause();
    [[nodiscard]] bool restart();
    void setMuted(bool muted);

    // Interleaved stereo; indices must be nondecreasing across accepted frames.
    [[nodiscard]] std::size_t enqueue(std::uint64_t firstFrame, std::span<const float> samples);
    [[nodiscard]] std::uint64_t getPlaybackCursor() const;
    [[nodiscard]] std::size_t getQueuedFrames() const;

    // Calls the same consumer as the device callback, without opening a device.
    void consumeDeterministic(std::span<float> output);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace Ftoy::Audio
