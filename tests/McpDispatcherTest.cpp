#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include "Mcp/Dispatcher.hpp"

using namespace std::chrono_literals;
using CommandType = Mcp::Command::Type;

TEST(McpDispatcherTest, ExecutesOnDrainingThreadAndReturnsResult)
{
    Mcp::Dispatcher queue(4);
    auto future = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    const auto thread = std::this_thread::get_id();
    queue.drain([&](Mcp::Command)
    {
        EXPECT_EQ(std::this_thread::get_id(), thread);
        return Mcp::DispatchResult("done");
    });
    EXPECT_EQ(future.get().value, "done");
}

TEST(McpDispatcherTest, QueueFullAndShutdownResolveWaiters)
{
    Mcp::Dispatcher queue(1);
    auto first = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    EXPECT_FALSE(queue.submit(Mcp::Command(CommandType::Status), 2s).error.empty());
    queue.shutdown();
    EXPECT_FALSE(first.get().error.empty());
    EXPECT_FALSE(queue.submit(Mcp::Command(CommandType::Status), 2s).error.empty());
}

TEST(McpDispatcherTest, ExpiredAndCancelledCommandsDoNotExecute)
{
    Mcp::Dispatcher queue(2);
    auto timed = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 10ms); });
    EXPECT_FALSE(timed.get().error.empty());
    std::atomic_bool cancelled = false;
    auto stopped = std::async(std::launch::async, [&]
    {
        return queue.submit(Mcp::Command(CommandType::Status), 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(stopped.get().error.empty());
    int count = 0;
    queue.drain([&](Mcp::Command) { ++count; return Mcp::DispatchResult(); });
    EXPECT_EQ(count, 0);
}

TEST(McpDispatcherTest, CancelledPassMutationDoesNotExecute)
{
    Mcp::Dispatcher queue;
    std::atomic_bool cancelled = false;
    auto request = std::async(std::launch::async, [&]
    {
        auto command = Mcp::Command(CommandType::ControlPasses);
        command.passAction = Mcp::Command::PassAction::Add;
        command.pass = "bufferA";
        return queue.submit(command, 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(request.get().error.empty());
    bool executed = false;
    queue.drain([&](Mcp::Command) { executed = true; return Mcp::DispatchResult(); });
    EXPECT_FALSE(executed);
}

TEST(McpDispatcherTest, CancelledChannelMutationDoesNotExecute)
{
    Mcp::Dispatcher queue;
    std::atomic_bool cancelled = false;
    auto request = std::async(std::launch::async, [&]
    {
        auto command = Mcp::Command(CommandType::ControlChannel);
        command.channelAction = Mcp::Command::ChannelAction::Set;
        command.channelPatch.source = App::ChannelSourceValue {Project::ChannelSource::Keyboard, {}, {}, -1};
        return queue.submit(command, 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(request.get().error.empty());
    bool executed = false;
    queue.drain([&](Mcp::Command) { executed = true; return Mcp::DispatchResult(); });
    EXPECT_FALSE(executed);
}

TEST(McpDispatcherTest, PreservesOrderingAndPropagatesErrors)
{
    Mcp::Dispatcher queue(2);
    auto a = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() < 1) std::this_thread::yield();
    auto b = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() < 2) std::this_thread::yield();
    int count = 0;
    queue.drain([&](Mcp::Command) -> Mcp::DispatchResult
    {
        if (++count == 1)
            return Mcp::DispatchResult("first");
        throw std::runtime_error("bad");
    });
    EXPECT_EQ(a.get().value, "first");
    EXPECT_EQ(b.get().error, "bad");
}

TEST(McpDispatcherTest, RunningRequestCanTimeOutWithoutBlockingOtherSubmissions)
{
    Mcp::Dispatcher queue(2);
    auto request = std::async(std::launch::async,
        [&] { return queue.submit(Mcp::Command(CommandType::Status), 40ms); });
    while (queue.pending() == 0) std::this_thread::yield();
    std::promise<void> started;
    std::promise<void> release;
    auto gate = release.get_future();
    auto drainer = std::async(std::launch::async, [&] {
        queue.drain([&](Mcp::Command) { started.set_value(); gate.wait(); return Mcp::DispatchResult("finished"); });
    });
    started.get_future().wait();
    EXPECT_EQ(request.get().error, "Request started; outcome is unknown");
    auto second = std::async(std::launch::async, [&] { return queue.submit(Mcp::Command(CommandType::Status), 1s); });
    while (queue.pending() == 0) std::this_thread::yield();
    queue.shutdown();
    EXPECT_FALSE(second.get().error.empty());
    release.set_value();
    drainer.get();
}

TEST(McpDispatcherTest, AppImageWaitsForPresentAndSharesQueueCapacity)
{
    Mcp::Dispatcher queue(1);
    auto image = std::async(std::launch::async,
        [&] { return queue.submit(Mcp::Command(CommandType::GetAppImage), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    EXPECT_FALSE(queue.submit(Mcp::Command(CommandType::Status), 2s).error.empty());
    int early = 0;
    queue.drain([&](Mcp::Command) { ++early; return Mcp::DispatchResult("too early"); });
    EXPECT_EQ(early, 0);
    EXPECT_EQ(image.wait_for(0ms), std::future_status::timeout);
    queue.drainCaptures([](Mcp::Command) { return Mcp::DispatchResult("presented"); });
    EXPECT_EQ(image.get().value, "presented");
}

TEST(McpDispatcherTest, DeferredCaptureCancellationAndShutdownNeverExecute)
{
    Mcp::Dispatcher queue(2);
    std::atomic_bool cancelled = false;
    auto image = std::async(std::launch::async, [&]
    {
        return queue.submit(Mcp::Command(CommandType::GetAppImage), 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    int count = 0;
    queue.drainCaptures([&](Mcp::Command) { ++count; return Mcp::DispatchResult(); });
    EXPECT_FALSE(image.get().error.empty());
    EXPECT_EQ(count, 0);
}

TEST(McpDispatcherTest, DeferredCaptureTimeoutAndShutdownResolveWithoutCapture)
{
    Mcp::Dispatcher queue(2);
    auto expired = std::async(std::launch::async,
        [&] { return queue.submit(Mcp::Command(CommandType::GetAppImage), 10ms); });
    EXPECT_FALSE(expired.get().error.empty());
    auto pending = std::async(std::launch::async,
        [&] { return queue.submit(Mcp::Command(CommandType::GetAppImage), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    queue.shutdown();
    EXPECT_FALSE(pending.get().error.empty());
    int count = 0;
    queue.drainCaptures([&](Mcp::Command) { ++count; return Mcp::DispatchResult(); });
    EXPECT_EQ(count, 0);
}
