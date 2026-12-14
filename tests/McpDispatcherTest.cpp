#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include "Mcp/Dispatcher.hpp"

using namespace std::chrono_literals;
using CommandType = Ftoy::Mcp::Command::Type;

TEST(McpDispatcherTest, ExecutesOnDrainingThreadAndReturnsResult)
{
    Ftoy::Mcp::Dispatcher queue(4);
    auto future = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    const auto thread = std::this_thread::get_id();
    queue.drain([&](Ftoy::Mcp::Command)
    {
        EXPECT_EQ(std::this_thread::get_id(), thread);
        return Ftoy::Mcp::DispatchResult("done");
    });
    EXPECT_EQ(future.get().value, "done");
}

TEST(McpDispatcherTest, QueueFullAndShutdownResolveWaiters)
{
    Ftoy::Mcp::Dispatcher queue(1);
    auto first = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    EXPECT_FALSE(queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s).error.empty());
    queue.shutdown();
    EXPECT_FALSE(first.get().error.empty());
    EXPECT_FALSE(queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s).error.empty());
}

TEST(McpDispatcherTest, ExpiredAndCancelledCommandsDoNotExecute)
{
    Ftoy::Mcp::Dispatcher queue(2);
    auto timed = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 10ms); });
    EXPECT_FALSE(timed.get().error.empty());
    std::atomic_bool cancelled = false;
    auto stopped = std::async(std::launch::async, [&]
    {
        return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(stopped.get().error.empty());
    int count = 0;
    queue.drain([&](Ftoy::Mcp::Command) { ++count; return Ftoy::Mcp::DispatchResult(); });
    EXPECT_EQ(count, 0);
}

TEST(McpDispatcherTest, CancelledPassMutationDoesNotExecute)
{
    Ftoy::Mcp::Dispatcher queue;
    std::atomic_bool cancelled = false;
    auto request = std::async(std::launch::async, [&]
    {
        auto command = Ftoy::Mcp::Command(CommandType::ControlPasses);
        command.passAction = Ftoy::Mcp::Command::PassAction::Add;
        command.pass = "bufferA";
        return queue.submit(command, 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(request.get().error.empty());
    bool executed = false;
    queue.drain([&](Ftoy::Mcp::Command) { executed = true; return Ftoy::Mcp::DispatchResult(); });
    EXPECT_FALSE(executed);
}

TEST(McpDispatcherTest, CancelledChannelMutationDoesNotExecute)
{
    Ftoy::Mcp::Dispatcher queue;
    std::atomic_bool cancelled = false;
    auto request = std::async(std::launch::async, [&]
    {
        auto command = Ftoy::Mcp::Command(CommandType::ControlChannel);
        command.channelAction = Ftoy::Mcp::Command::ChannelAction::Set;
        command.channelPatch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Keyboard, {}, {}, -1};
        return queue.submit(command, 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    EXPECT_FALSE(request.get().error.empty());
    bool executed = false;
    queue.drain([&](Ftoy::Mcp::Command) { executed = true; return Ftoy::Mcp::DispatchResult(); });
    EXPECT_FALSE(executed);
}

TEST(McpDispatcherTest, PreservesOrderingAndPropagatesErrors)
{
    Ftoy::Mcp::Dispatcher queue(2);
    auto a = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() < 1) std::this_thread::yield();
    auto b = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s); });
    while (queue.pending() < 2) std::this_thread::yield();
    int count = 0;
    queue.drain([&](Ftoy::Mcp::Command) -> Ftoy::Mcp::DispatchResult
    {
        if (++count == 1)
            return Ftoy::Mcp::DispatchResult("first");
        throw std::runtime_error("bad");
    });
    EXPECT_EQ(a.get().value, "first");
    EXPECT_EQ(b.get().error, "bad");
}

TEST(McpDispatcherTest, RunningRequestCanTimeOutWithoutBlockingOtherSubmissions)
{
    Ftoy::Mcp::Dispatcher queue(2);
    auto request = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 40ms); });
    while (queue.pending() == 0) std::this_thread::yield();
    std::promise<void> started;
    std::promise<void> release;
    auto gate = release.get_future();
    auto drainer = std::async(std::launch::async, [&] {
        queue.drain([&](Ftoy::Mcp::Command) { started.set_value(); gate.wait(); return Ftoy::Mcp::DispatchResult("finished"); });
    });
    started.get_future().wait();
    EXPECT_EQ(request.get().error, "Request started; outcome is unknown");
    auto second = std::async(std::launch::async, [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 1s); });
    while (queue.pending() == 0) std::this_thread::yield();
    queue.shutdown();
    EXPECT_FALSE(second.get().error.empty());
    release.set_value();
    drainer.get();
}

TEST(McpDispatcherTest, AppImageWaitsForPresentAndSharesQueueCapacity)
{
    Ftoy::Mcp::Dispatcher queue(1);
    auto image = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::GetAppImage), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    EXPECT_FALSE(queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s).error.empty());
    int early = 0;
    queue.drain([&](Ftoy::Mcp::Command) { ++early; return Ftoy::Mcp::DispatchResult("too early"); });
    EXPECT_EQ(early, 0);
    EXPECT_EQ(image.wait_for(0ms), std::future_status::timeout);
    queue.drainCaptures([](Ftoy::Mcp::Command) { return Ftoy::Mcp::DispatchResult("presented"); });
    EXPECT_EQ(image.get().value, "presented");
}

TEST(McpDispatcherTest, DeferredCaptureCancellationAndShutdownNeverExecute)
{
    Ftoy::Mcp::Dispatcher queue(2);
    std::atomic_bool cancelled = false;
    auto image = std::async(std::launch::async, [&]
    {
        return queue.submit(Ftoy::Mcp::Command(CommandType::GetAppImage), 2s, [&] { return cancelled.load(); });
    });
    while (queue.pending() == 0) std::this_thread::yield();
    cancelled = true;
    int count = 0;
    queue.drainCaptures([&](Ftoy::Mcp::Command) { ++count; return Ftoy::Mcp::DispatchResult(); });
    EXPECT_FALSE(image.get().error.empty());
    EXPECT_EQ(count, 0);
}

TEST(McpDispatcherTest, DeferredCaptureTimeoutAndShutdownResolveWithoutCapture)
{
    Ftoy::Mcp::Dispatcher queue(2);
    auto expired = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::GetAppImage), 10ms); });
    EXPECT_FALSE(expired.get().error.empty());
    auto pending = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::GetAppImage), 2s); });
    while (queue.pending() == 0) std::this_thread::yield();
    queue.shutdown();
    EXPECT_FALSE(pending.get().error.empty());
    int count = 0;
    queue.drainCaptures([&](Ftoy::Mcp::Command) { ++count; return Ftoy::Mcp::DispatchResult(); });
    EXPECT_EQ(count, 0);
}

TEST(McpDispatcherTest, DeferredCompletionDoesNotBlockOtherCommands)
{
    Ftoy::Mcp::Dispatcher queue;
    auto first = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Compile), 2s); });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (queue.pending() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    ASSERT_EQ(queue.pending(), 1u);
    Ftoy::Mcp::Dispatcher::Completion completion;
    queue.drainDeferred([&](Ftoy::Mcp::Command, Ftoy::Mcp::Dispatcher::Completion done)
        -> std::optional<Ftoy::Mcp::DispatchResult>
    {
        completion = std::move(done);
        return std::nullopt;
    });
    EXPECT_EQ(first.wait_for(0ms), std::future_status::timeout);
    auto second = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Status), 2s); });
    const auto secondDeadline = std::chrono::steady_clock::now() + 2s;
    while (queue.pending() == 0 && std::chrono::steady_clock::now() < secondDeadline) std::this_thread::yield();
    ASSERT_EQ(queue.pending(), 1u);
    queue.drain([](Ftoy::Mcp::Command) { return Ftoy::Mcp::DispatchResult("frame continued"); });
    EXPECT_EQ(second.get().value, "frame continued");
    completion(Ftoy::Mcp::DispatchResult("finished"));
    EXPECT_EQ(first.get().value, "finished");
}

TEST(McpDispatcherTest, DeferredShutdownAndLateCompletionAreSafe)
{
    Ftoy::Mcp::Dispatcher::Completion completion;
    auto queue = std::make_unique<Ftoy::Mcp::Dispatcher>();
    auto* dispatcher = queue.get();
    auto pending = std::async(std::launch::async,
        [dispatcher] { return dispatcher->submit(Ftoy::Mcp::Command(CommandType::Compile), 2s); });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (queue->pending() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    ASSERT_EQ(queue->pending(), 1u);
    queue->drainDeferred([&](Ftoy::Mcp::Command, Ftoy::Mcp::Dispatcher::Completion done)
        -> std::optional<Ftoy::Mcp::DispatchResult>
    {
        completion = std::move(done);
        return std::nullopt;
    });
    queue->shutdown();
    EXPECT_EQ(pending.get().error, "Application is shutting down");
    queue.reset();
    completion(Ftoy::Mcp::DispatchResult("late"));
}

TEST(McpDispatcherTest, DeferredTimeoutAllowsSafeLateCompletion)
{
    Ftoy::Mcp::Dispatcher queue;
    auto pending = std::async(std::launch::async,
        [&] { return queue.submit(Ftoy::Mcp::Command(CommandType::Compile), 200ms); });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (queue.pending() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    ASSERT_EQ(queue.pending(), 1u);
    Ftoy::Mcp::Dispatcher::Completion completion;
    queue.drainDeferred([&](Ftoy::Mcp::Command, Ftoy::Mcp::Dispatcher::Completion done)
        -> std::optional<Ftoy::Mcp::DispatchResult>
    {
        completion = std::move(done);
        return std::nullopt;
    });
    EXPECT_EQ(pending.get().error, "Request started; outcome is unknown");
    completion(Ftoy::Mcp::DispatchResult("late"));
}

TEST(McpDispatcherTest, DeferredCancellationAllowsSafeLateCompletion)
{
    Ftoy::Mcp::Dispatcher queue;
    std::atomic_bool cancelled = false;
    auto pending = std::async(std::launch::async, [&]
    {
        return queue.submit(Ftoy::Mcp::Command(CommandType::Compile), 2s, [&] { return cancelled.load(); });
    });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (queue.pending() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    ASSERT_EQ(queue.pending(), 1u);
    Ftoy::Mcp::Dispatcher::Completion completion;
    queue.drainDeferred([&](Ftoy::Mcp::Command, Ftoy::Mcp::Dispatcher::Completion done)
        -> std::optional<Ftoy::Mcp::DispatchResult>
    {
        completion = std::move(done);
        return std::nullopt;
    });
    cancelled = true;
    EXPECT_EQ(pending.get().error, "Request started; outcome is unknown");
    completion(Ftoy::Mcp::DispatchResult("late"));
}
