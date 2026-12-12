#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "Assets/VideoConfig.hpp"
#include "Assets/VideoDecoder.hpp"


namespace Ftoy::Assets
{

class VideoQueue
{
public:
    struct Frame
    {
        std::span<const std::uint8_t> pixels;
        double pts = 0;
        double absoluteTime = 0;
        std::uint64_t generation = 0;
        std::uint64_t sequence = 0;
        std::size_t slot = 0;
    };

    struct Hooks
    {
        void (*onReserved)(void*) = nullptr;
        void* context = nullptr;
        void (*onDecoded)(void*, VideoFrameInfo&) = nullptr;
        void (*onInitializing)(void*) = nullptr;
    };

    explicit VideoQueue(const std::filesystem::path& path);
    VideoQueue(const std::filesystem::path& path, Hooks hooks);
    ~VideoQueue();
    VideoQueue(const VideoQueue&) = delete;
    VideoQueue& operator=(const VideoQueue&) = delete;

    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] bool initialized() const;
    bool waitUntilInitialized();
    // Never waits for the worker. The returned frame must be released after use.
    bool acquire(double target, Frame& result);
    // Reserve the earliest published frame without discarding later frames.
    bool acquireFirst(Frame& result);
    void release(const Frame& frame);
    // For deterministic offline execution only; interactive playback uses acquire().
    bool waitUntilFull();
    bool waitForTarget(double target);
    bool waitUntilProducerBlocked();
    // Asynchronously restart and advance to target, invalidating older results.
    void reset(double target = 0);
    [[nodiscard]] std::string error() const;

private:
    enum class Ownership { Free, Writing, Ready, Reading };
    struct Slot
    {
        std::vector<std::uint8_t> pixels;
        VideoFrameInfo frame;
        double absoluteTime = 0;
        std::uint64_t generation = 0;
        std::uint64_t sequence = 0;
        Ownership ownership = Ownership::Free;
    };
    void run(const std::filesystem::path& path, std::stop_token stop);

    int videoWidth = 0;
    int videoHeight = 0;
    std::array<Slot, videoQueueCapacity> slots;
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::uint64_t generation = 0;
    double resetTarget = 0;
    std::string failure;
    Hooks hooks;
    bool producerBlocked = false;
    bool stopping = false;
    bool initializationDone = false;
    std::jthread worker;
};

} // namespace Ftoy::Assets
