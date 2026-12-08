#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <miniaudio.h>

#include "Audio/AudioConfig.hpp"

#include "AudioOutput.hpp"


namespace Ftoy::Audio
{
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

struct AudioOutput::Impl
{
    std::array<float, queueCapacityFrames * channelCount> storage {};
    std::array<std::uint64_t, queueCapacityFrames> indices {};
    ma_pcm_rb ring {};
    ma_device device {};
    std::atomic<std::uint64_t> cursor { 0 };
    std::atomic<bool> playing { false };
    std::atomic<bool> muted { false };
    std::size_t writePosition = 0;
    std::size_t readPosition = 0;
    std::uint64_t nextAccepted = 0;
    bool deterministic = false;
    bool deviceInitialized = false;
    bool deviceFailed = false;

    Impl()
    {
        if (ma_pcm_rb_init(ma_format_f32, channelCount, queueCapacityFrames, storage.data(), nullptr, &ring) !=
            MA_SUCCESS)
            throw std::runtime_error("Cannot initialize audio queue");
    }

    ~Impl()
    {
        if (deviceInitialized)
            ma_device_uninit(&device);
        ma_pcm_rb_uninit(&ring);
    }

    void consume(float* output, const ma_uint32 frameCount)
    {
        std::fill_n(output, static_cast<std::size_t>(frameCount) * channelCount, 0.0f);
        if (!playing.load(std::memory_order_acquire))
            return;
        const auto silence = muted.load(std::memory_order_acquire);
        auto position = cursor.load(std::memory_order_relaxed);
        auto remainingOutput = frameCount;
        auto available = ma_pcm_rb_available_read(&ring);
        while (remainingOutput > 0 && available > 0)
        {
            auto count = available;
            void* data = nullptr;
            if (ma_pcm_rb_acquire_read(&ring, &count, &data) != MA_SUCCESS || count == 0)
                break;
            assert(data != nullptr);
            const auto* pcm = static_cast<const float*>(data);
            ma_uint32 consumed = 0;
            while (consumed < count && remainingOutput > 0)
            {
                const auto index = indices[(readPosition + consumed) % queueCapacityFrames];
                if (index < position)
                {
                    ++consumed;
                    continue;
                }
                if (index > position)
                {
                    const auto gap = static_cast<ma_uint32>(std::min<std::uint64_t>(index - position, remainingOutput));
                    position += gap;
                    output += static_cast<std::size_t>(gap) * channelCount;
                    remainingOutput -= gap;
                    continue;
                }
                for (int channel = 0; channel < channelCount; ++channel)
                    output[channel] = silence ? 0.0f : pcm[static_cast<std::size_t>(consumed) * channelCount + channel];
                output += channelCount;
                ++position;
                --remainingOutput;
                ++consumed;
            }
            if (consumed == 0)
                break;
            ma_pcm_rb_commit_read(&ring, consumed);
            readPosition = (readPosition + consumed) % queueCapacityFrames;
            available -= consumed;
        }
        position += remainingOutput;
        cursor.store(position, std::memory_order_release);
    }

    static void callback(ma_device* device, void* output, const void*, const ma_uint32 frameCount)
    {
        assert(device != nullptr);
        assert(output != nullptr);
        auto* self = static_cast<Impl*>(device->pUserData);
        assert(self != nullptr);
        self->consume(static_cast<float*>(output), frameCount);
    }
};

AudioOutput::AudioOutput() : impl(std::make_unique<Impl>())
{
}

AudioOutput::~AudioOutput() = default;

bool AudioOutput::startDevice()
{
    if (impl->deviceFailed || impl->deterministic)
        return false;
    if (!impl->deviceInitialized)
    {
        auto config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = channelCount;
        config.sampleRate = sampleRate;
        config.dataCallback = Impl::callback;
        config.pUserData = impl.get();
        if (ma_device_init(nullptr, &config, &impl->device) != MA_SUCCESS)
        {
            impl->deviceFailed = true;
            return false;
        }
        impl->deviceInitialized = true;
    }
    return resume();
}

void AudioOutput::startDeterministic()
{
    if (impl->deviceInitialized)
        throw std::logic_error("Audio device already initialized");
    impl->deterministic = true;
    impl->playing.store(true, std::memory_order_release);
}

bool AudioOutput::resume()
{
    if (impl->deviceFailed || (!impl->deterministic && !impl->deviceInitialized))
        return false;
    if (impl->playing.exchange(true, std::memory_order_acq_rel))
        return true;
    if (impl->deviceInitialized && ma_device_start(&impl->device) != MA_SUCCESS)
    {
        impl->playing.store(false, std::memory_order_release);
        impl->deviceFailed = true;
        return false;
    }
    return true;
}

bool AudioOutput::pause()
{
    impl->playing.store(false, std::memory_order_release);
    if (impl->deviceInitialized && ma_device_stop(&impl->device) != MA_SUCCESS)
    {
        ma_device_uninit(&impl->device);
        impl->deviceInitialized = false;
        impl->deviceFailed = true;
    }
    return !impl->deviceFailed;
}

bool AudioOutput::restart()
{
    const auto wasPlaying = impl->playing.load(std::memory_order_acquire);
    if (!pause())
        return false;
    ma_pcm_rb_reset(&impl->ring);
    impl->writePosition = 0;
    impl->readPosition = 0;
    impl->nextAccepted = 0;
    impl->cursor.store(0, std::memory_order_release);
    if (wasPlaying)
        return resume();
    return !impl->deviceFailed;
}

void AudioOutput::setMuted(const bool muted)
{
    impl->muted.store(muted, std::memory_order_release);
}

std::size_t AudioOutput::enqueue(const std::uint64_t firstFrame, const std::span<const float> samples)
{
    if (samples.size() % channelCount != 0 || firstFrame < impl->nextAccepted ||
        samples.size() / channelCount > std::numeric_limits<std::uint64_t>::max() - firstFrame)
        throw std::invalid_argument("Invalid indexed stereo PCM");
    auto remaining = samples.size() / channelCount;
    auto written = std::size_t { 0 };
    while (remaining > 0)
    {
        auto count = static_cast<ma_uint32>(std::min<std::size_t>(remaining, queueCapacityFrames));
        void* data = nullptr;
        if (ma_pcm_rb_acquire_write(&impl->ring, &count, &data) != MA_SUCCESS || count == 0)
            break;
        assert(data != nullptr);
        auto* pcm = static_cast<float*>(data);
        for (ma_uint32 i = 0; i < count; ++i)
        {
            impl->indices[(impl->writePosition + i) % queueCapacityFrames] = firstFrame + written + i;
            for (int channel = 0; channel < channelCount; ++channel)
            {
                const auto value = samples[(written + i) * channelCount + channel];
                pcm[static_cast<std::size_t>(i) * channelCount + channel] =
                    std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
            }
        }
        ma_pcm_rb_commit_write(&impl->ring, count);
        impl->writePosition = (impl->writePosition + count) % queueCapacityFrames;
        written += count;
        remaining -= count;
    }
    if (written > 0)
        impl->nextAccepted = firstFrame + written;
    return written;
}

std::uint64_t AudioOutput::getPlaybackCursor() const
{
    return impl->cursor.load(std::memory_order_acquire);
}

std::size_t AudioOutput::getQueuedFrames() const
{
    return ma_pcm_rb_available_read(&impl->ring);
}

void AudioOutput::consumeDeterministic(const std::span<float> output)
{
    if (!impl->deterministic || output.size() % channelCount != 0 ||
        output.size() / channelCount > std::numeric_limits<ma_uint32>::max())
        throw std::invalid_argument("Invalid deterministic audio output");
    impl->consume(output.data(), static_cast<ma_uint32>(output.size() / channelCount));
}
} // namespace Ftoy::Audio
