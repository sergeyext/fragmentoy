#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <limits>
#include <semaphore>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include "Assets/VideoConfig.hpp"
#include "Assets/VideoDecoder.hpp"
#include "Assets/VideoQueue.hpp"
#include "Assets/VideoTiming.hpp"


static std::atomic<bool> trackAllocations = false;
static std::atomic<std::size_t> allocationCount = 0;

void* operator new(const std::size_t size)
{
    if (trackAllocations.load(std::memory_order_relaxed)) allocationCount.fetch_add(1, std::memory_order_relaxed);
    if (auto* pointer = std::malloc(size == 0 ? 1 : size)) return pointer;
    throw std::bad_alloc();
}

void operator delete(void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

using Ftoy::Assets::VideoDecoder;
using Ftoy::Assets::VideoFrameInfo;

TEST(VideoDecoder, DecodesAndRewindsBundledVideos)
{
    const struct { const char* file; int width; int height; } videos[] = {
        {"3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153.ogv", 400, 300},
        {"35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm", 640, 360},
        {"c3a071ecf273428bc72fc72b2dd972671de8da420a2d4f917b75d20e1c24b34c.ogv", 640, 360},
        {"e81e818ac76a8983d746784b423178ee9f6cdcdf7f8e8d719341a6fe2d2ab303.webm", 512, 396},
    };
    for (const auto& video : videos)
    {
        SCOPED_TRACE(video.file);
        VideoDecoder decoder(std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" / video.file);
        ASSERT_EQ(decoder.width(), video.width);
        ASSERT_EQ(decoder.height(), video.height);
        std::vector<std::uint8_t> pixels(decoder.frameBytes());
        VideoFrameInfo info;
        ASSERT_TRUE(decoder.next(pixels, info));
        EXPECT_DOUBLE_EQ(info.pts, 0);
        for (std::size_t i = 3; i < pixels.size(); i += 4) ASSERT_EQ(pixels[i], 255);
        const auto first = pixels;
        ASSERT_TRUE(decoder.next(pixels, info));
        EXPECT_GT(info.pts, 0);
        decoder.rewind();
        ASSERT_TRUE(decoder.next(pixels, info));
        EXPECT_DOUBLE_EQ(info.pts, 0);
        EXPECT_EQ(pixels, first);
    }
}

TEST(VideoDecoder, RejectsMissingInput)
{
    EXPECT_THROW(VideoDecoder("missing-video.webm"), std::runtime_error);
}

TEST(VideoQueue, FullQueueOwnershipResetAndReuse)
{
    using Ftoy::Assets::VideoQueue;
    VideoQueue queue(std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm");
    ASSERT_TRUE(queue.waitUntilFull());
    VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(0, frame));
    EXPECT_DOUBLE_EQ(frame.pts, 0);
    const auto first = std::vector<std::uint8_t>(frame.pixels.begin(), frame.pixels.end());
    queue.reset();
    EXPECT_EQ(std::vector<std::uint8_t>(frame.pixels.begin(), frame.pixels.end()), first);
    queue.release(frame);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.acquire(0, frame));
    EXPECT_DOUBLE_EQ(frame.pts, 0);
    EXPECT_EQ(std::vector<std::uint8_t>(frame.pixels.begin(), frame.pixels.end()), first);
    queue.release(frame);
}

TEST(VideoDecoder, DrainsAtEndAndCanRewind)
{
    VideoDecoder decoder(std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153.ogv");
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    auto previous = 0.0;
    auto count = 0;
    while (decoder.next(pixels, info))
    {
        ASSERT_GE(info.pts, previous);
        previous = info.pts;
        ASSERT_LT(++count, 100000);
    }
    EXPECT_GT(count, 1);
    EXPECT_FALSE(decoder.next(pixels, info));
    decoder.rewind();
    ASSERT_TRUE(decoder.next(pixels, info));
    EXPECT_DOUBLE_EQ(info.pts, 0);
}

TEST(VideoQueue, SelectsTimestampBoundariesAndSeeks)
{
    using Ftoy::Assets::VideoQueue;
    VideoQueue queue(std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm");
    ASSERT_TRUE(queue.waitUntilFull());
    VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(0.0, frame));
    EXPECT_DOUBLE_EQ(frame.pts, 0.0);
    queue.release(frame);
    ASSERT_FALSE(queue.acquire(0.001, frame));
    ASSERT_TRUE(queue.acquire(0.04, frame));
    EXPECT_GT(frame.pts, 0.0);
    EXPECT_LE(frame.pts, 0.04);
    queue.release(frame);
    queue.reset(1.0);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.acquire(1.0, frame));
    EXPECT_GT(frame.pts, 0.9);
    EXPECT_LE(frame.pts, 1.0);
    EXPECT_EQ(frame.generation, 1);
    queue.release(frame);
}

TEST(VideoDecoder, MatchesIndependentFirstFrameColorAndOrientation)
{
    VideoDecoder decoder(std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153.ogv");
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    ASSERT_TRUE(decoder.next(pixels, info));
    // Reference values from an independent FFmpeg CLI decode to top-down RGBA.
    const struct { int x; int y; std::array<int, 3> rgb; } samples[] = {
        {0, 0, {37, 38, 28}}, {200, 0, {67, 68, 60}}, {0, 299, {37, 41, 26}},
        {200, 299, {64, 65, 57}}, {200, 150, {98, 99, 91}},
    };
    for (const auto& sample : samples)
        for (std::size_t component = 0; component < sample.rgb.size(); ++component)
            EXPECT_NEAR(pixels[(sample.y * 400 + sample.x) * 4 + component], sample.rgb[component], 3);
}

TEST(VideoQueue, ReusesFixedSlotsWhileAdvancingInPresentationOrder)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    VideoDecoder decoder(path);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    std::array<double, 20> timestamps {};
    for (auto& timestamp : timestamps)
    {
        VideoFrameInfo info;
        ASSERT_TRUE(decoder.next(pixels, info));
        timestamp = info.pts;
    }
    Ftoy::Assets::VideoQueue queue(path);
    std::array<const std::uint8_t*, Ftoy::Assets::videoQueueCapacity> addresses {};
    for (const auto timestamp : timestamps)
    {
        ASSERT_TRUE(queue.waitUntilFull());
        Ftoy::Assets::VideoQueue::Frame frame;
        ASSERT_TRUE(queue.acquire(timestamp, frame));
        EXPECT_DOUBLE_EQ(frame.pts, timestamp);
        ASSERT_LT(frame.slot, addresses.size());
        if (addresses[frame.slot] != nullptr) EXPECT_EQ(frame.pixels.data(), addresses[frame.slot]);
        addresses[frame.slot] = frame.pixels.data();
        queue.release(frame);
    }
    for (const auto* address : addresses) EXPECT_NE(address, nullptr);
}

TEST(VideoQueue, DistinguishesLoopEpochs)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153.ogv";
    VideoDecoder decoder(path);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    auto previous = 0.0;
    auto last = 0.0;
    auto lastDuration = 0.0;
    while (decoder.next(pixels, info))
    {
        previous = last;
        last = info.pts;
        lastDuration = info.duration;
    }
    const auto duration = last + (lastDuration > 0 ? lastDuration : last - previous);
    ASSERT_GT(duration, 0);
    Ftoy::Assets::VideoQueue queue(path);
    for (int epoch = 1; epoch <= 2; ++epoch)
    {
        queue.reset(duration * epoch + 0.001);
        ASSERT_TRUE(queue.waitUntilFull());
        Ftoy::Assets::VideoQueue::Frame frame;
        ASSERT_TRUE(queue.acquire(duration * epoch + 0.001, frame));
        EXPECT_NEAR(frame.absoluteTime, duration * epoch, 0.000001);
        EXPECT_DOUBLE_EQ(frame.pts, 0);
        queue.release(frame);
    }
}

TEST(VideoQueue, DeterministicWaitAdvancesPastAFullQueue)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    VideoDecoder decoder(path);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    auto expected = 0.0;
    while (decoder.next(pixels, info) && info.pts <= 1.0) expected = info.pts;
    Ftoy::Assets::VideoQueue queue(path);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.waitForTarget(1.0));
    Ftoy::Assets::VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(1.0, frame));
    EXPECT_DOUBLE_EQ(frame.pts, expected);
    queue.release(frame);
}

TEST(VideoQueue, HandoffDoesNotAllocateFrameBuffersOrMetadata)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    VideoDecoder decoder(path);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    std::array<double, 20> timestamps {};
    for (auto& timestamp : timestamps)
    {
        VideoFrameInfo info;
        ASSERT_TRUE(decoder.next(pixels, info));
        timestamp = info.pts;
    }
    Ftoy::Assets::VideoQueue queue(path);
    ASSERT_TRUE(queue.waitUntilFull());
    allocationCount = 0;
    trackAllocations = true;
    auto success = true;
    for (const auto timestamp : timestamps)
    {
        if (!queue.waitUntilFull()) { success = false; break; }
        Ftoy::Assets::VideoQueue::Frame frame;
        if (!queue.acquire(timestamp, frame)) { success = false; break; }
        queue.release(frame);
    }
    trackAllocations = false;
    EXPECT_TRUE(success);
    EXPECT_EQ(allocationCount.load(), 0);
}

TEST(VideoQueue, CancelsWhenFullAndWhenStarting)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    {
        Ftoy::Assets::VideoQueue queue(path);
        ASSERT_TRUE(queue.waitUntilProducerBlocked());
    }
    {
        Ftoy::Assets::VideoQueue queue(path);
    }
}

TEST(VideoQueue, ResetInvalidatesAnInFlightWrite)
{
    struct Gate
    {
        std::binary_semaphore reserved {0};
        std::binary_semaphore proceed {0};
        std::atomic<bool> first = true;
    } gate;
    const auto pauseFirstWrite = +[](void* context) {
        auto& gate = *static_cast<Gate*>(context);
        if (gate.first.exchange(false))
        {
            gate.reserved.release();
            gate.proceed.acquire();
        }
    };
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    Ftoy::Assets::VideoQueue queue(path, {pauseFirstWrite, &gate});
    gate.reserved.acquire();
    queue.reset();
    gate.proceed.release();
    ASSERT_TRUE(queue.waitUntilFull());
    Ftoy::Assets::VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(0, frame));
    EXPECT_EQ(frame.generation, 1);
    EXPECT_DOUBLE_EQ(frame.pts, 0);
    queue.release(frame);
}

TEST(VideoQueue, EqualPresentationTimesSelectMostRecentlyPublishedFrame)
{
    const auto sameTimestamp = +[](void*, VideoFrameInfo& info) { info.pts = 0; };
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    Ftoy::Assets::VideoQueue queue(path, {nullptr, nullptr, sameTimestamp});
    ASSERT_TRUE(queue.waitUntilProducerBlocked());
    Ftoy::Assets::VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquireFirst(frame));
    EXPECT_EQ(frame.sequence, 1u);
    EXPECT_EQ(frame.slot, 0u);
    queue.release(frame);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.acquire(0, frame));
    const auto firstSequence = frame.sequence;
    queue.release(frame);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.acquire(0, frame));
    EXPECT_GT(frame.sequence, firstSequence);
    queue.release(frame);
}

TEST(VideoQueue, InitializesStorageOnWorkerBeforePublishingFrames)
{
    struct Gate
    {
        std::binary_semaphore started {0};
        std::binary_semaphore proceed {0};
    } gate;
    const auto pause = +[](void* context)
    {
        auto& gate = *static_cast<Gate*>(context);
        gate.started.release();
        gate.proceed.acquire();
    };
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    Ftoy::Assets::VideoQueue queue(path, {nullptr, &gate, nullptr, pause});
    gate.started.acquire();
    EXPECT_FALSE(queue.initialized());
    EXPECT_EQ(queue.width(), 0);
    Ftoy::Assets::VideoQueue::Frame frame;
    EXPECT_FALSE(queue.acquireFirst(frame));
    gate.proceed.release();
    ASSERT_TRUE(queue.waitUntilInitialized());
    EXPECT_EQ(queue.width(), 640);
    EXPECT_EQ(queue.height(), 360);
    ASSERT_TRUE(queue.waitUntilFull());
    ASSERT_TRUE(queue.acquireFirst(frame));
    EXPECT_EQ(frame.pixels.size(), 640u * 360u * 4u);
    queue.release(frame);
}

TEST(VideoQueue, IgnoresFailureFromAStaleWrite)
{
    struct Gate
    {
        std::binary_semaphore reserved {0};
        std::binary_semaphore proceed {0};
        std::atomic<bool> first = true;
    } gate;
    const auto failFirstWrite = +[](void* context) {
        auto& gate = *static_cast<Gate*>(context);
        if (gate.first.exchange(false))
        {
            gate.reserved.release();
            gate.proceed.acquire();
            throw std::runtime_error("Outdated decode failure");
        }
    };
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    Ftoy::Assets::VideoQueue queue(path, {failFirstWrite, &gate});
    gate.reserved.acquire();
    queue.reset();
    gate.proceed.release();
    ASSERT_TRUE(queue.waitUntilFull());
    EXPECT_TRUE(queue.error().empty());
    Ftoy::Assets::VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(0, frame));
    EXPECT_EQ(frame.generation, 1);
    queue.release(frame);
}

TEST(VideoQueue, ReducesLongTargetsToLoopEpochWithoutDecodingEveryLoop)
{
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153.ogv";
    VideoDecoder decoder(path);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    auto previous = 0.0;
    auto last = 0.0;
    auto duration = 0.0;
    auto frameCount = std::size_t {0};
    while (decoder.next(pixels, info))
    {
        previous = last;
        last = info.pts;
        duration = info.duration;
        ++frameCount;
    }
    duration = last + (duration > 0 ? duration : last - previous);
    ASSERT_GT(duration, 0);
    std::atomic<std::size_t> decoded = 0;
    const auto count = +[](void* context, VideoFrameInfo&) {
        static_cast<std::atomic<std::size_t>*>(context)->fetch_add(1);
    };
    Ftoy::Assets::VideoQueue queue(path, {nullptr, &decoded, count});
    const auto target = duration * 100000 + 0.001;
    queue.reset(target);
    ASSERT_TRUE(queue.waitUntilFull());
    Ftoy::Assets::VideoQueue::Frame frame;
    ASSERT_TRUE(queue.acquire(target, frame));
    EXPECT_NEAR(frame.absoluteTime, duration * 100000, 0.001);
    EXPECT_DOUBLE_EQ(frame.pts, 0);
    queue.release(frame);
    EXPECT_LT(decoded.load(), frameCount / 2);
}

TEST(VideoDecoder, RejectsExistingMalformedInput)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("fragmentoy-invalid-video-" + std::to_string(stamp) + ".webm");
    {
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file.is_open());
        file << "not a video";
    }
    EXPECT_THROW((void) VideoDecoder {path}, std::runtime_error);
    std::error_code error;
    std::filesystem::remove(path, error);
    EXPECT_FALSE(error);
}

TEST(VideoQueue, ShutsDownWithNoReadyFrames)
{
    struct Gate
    {
        std::binary_semaphore reserved {0};
        std::binary_semaphore proceed {0};
    } gate;
    const auto pause = +[](void* context) {
        auto& gate = *static_cast<Gate*>(context);
        gate.reserved.release();
        gate.proceed.acquire();
    };
    const auto path = std::filesystem::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    auto queue = std::make_unique<Ftoy::Assets::VideoQueue>(path, Ftoy::Assets::VideoQueue::Hooks {pause, &gate});
    gate.reserved.acquire();
    Ftoy::Assets::VideoQueue::Frame frame;
    EXPECT_FALSE(queue->acquire(0, frame));
    std::binary_semaphore destructionStarted {0};
    std::jthread destroyer([queue = std::move(queue), &destructionStarted]() mutable {
        destructionStarted.release();
        queue.reset();
    });
    destructionStarted.acquire();
    gate.proceed.release();
}

TEST(VideoDecoder, NormalizesNonzeroStartAndBt709LimitedRange)
{
    VideoDecoder decoder(std::filesystem::path(FRAGMENTOY_VIDEO_FIXTURES) / "video-start-bt709.webm");
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    ASSERT_TRUE(decoder.next(pixels, info));
    EXPECT_DOUBLE_EQ(info.pts, 0);
    const std::array<int, 3> expected = {116, 0, 242};
    for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(pixels[i], expected[i], 3);
    ASSERT_TRUE(decoder.next(pixels, info));
    EXPECT_NEAR(info.pts, 0.5, 0.001);
    decoder.rewind();
    ASSERT_TRUE(decoder.next(pixels, info));
    EXPECT_DOUBLE_EQ(info.pts, 0);
    decoder.seek(1.1);
    ASSERT_TRUE(decoder.next(pixels, info));
    EXPECT_LE(info.pts, 1.1);
}

TEST(VideoTiming, HandlesMissingAndInvalidTimestampsAndDurations)
{
    Ftoy::Assets::VideoTimestampState state;
    const auto missing = std::numeric_limits<double>::quiet_NaN();
    auto frame = Ftoy::Assets::normalizeVideoTimestamp(state, 5.0, 0.5);
    EXPECT_DOUBLE_EQ(frame.pts, 0);
    frame = Ftoy::Assets::normalizeVideoTimestamp(state, missing, missing);
    EXPECT_DOUBLE_EQ(frame.pts, 0.5);
    EXPECT_DOUBLE_EQ(frame.duration, 0);
    frame = Ftoy::Assets::normalizeVideoTimestamp(state, missing, -1);
    EXPECT_DOUBLE_EQ(frame.pts, 0.5);
    EXPECT_DOUBLE_EQ(frame.duration, 0);
    frame = Ftoy::Assets::normalizeVideoTimestamp(state, 5.25, 0.25);
    EXPECT_DOUBLE_EQ(frame.pts, 0.5);
    EXPECT_DOUBLE_EQ(frame.duration, 0.25);
}

TEST(VideoDecoder, RespectsBt709FullRange)
{
    VideoDecoder decoder(std::filesystem::path(FRAGMENTOY_VIDEO_FIXTURES) / "video-full-bt709.webm");
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    VideoFrameInfo info;
    ASSERT_TRUE(decoder.next(pixels, info));
    const std::array<int, 3> expected = {118, 0, 255};
    for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(pixels[i], expected[i], 3);
}
