#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

#include <gtest/gtest.h>

#include "Render/ShaderPreparationWorker.hpp"


using namespace Ftoy::Render;
using namespace std::chrono_literals;

TEST(ShaderPreparationWorker, CopiesInputAndRunsOnOwnedThread)
{
    const auto caller = std::this_thread::get_id();
    auto workerThread = std::thread::id {};
    ShaderPreparationWorker worker([&](const auto& input)
    {
        workerThread = std::this_thread::get_id();
        PreparedShader result;
        result.source = input.source;
        return result;
    });
    ShaderPreparationInput input;
    input.source = "original";
    const auto generation = worker.submit({ input });
    input.source = "changed";
    const auto result = worker.waitFor(generation, 5s);
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->shaders.size(), 1u);
    EXPECT_EQ(result->shaders[0].source, "original");
    EXPECT_GE(result->duration, 0.0);
    EXPECT_EQ(result->generation, generation);
    EXPECT_NE(workerThread, caller);
    EXPECT_FALSE(worker.poll().has_value());
}

TEST(ShaderPreparationWorker, ReplacesPendingAndRejectsStaleResults)
{
    std::mutex mutex;
    std::condition_variable condition;
    auto started = false;
    auto release = false;
    auto calls = 0;
    ShaderPreparationWorker worker([&](const auto& input)
    {
        auto lock = std::unique_lock(mutex);
        ++calls;
        if (calls == 1)
        {
            started = true;
            condition.notify_all();
            condition.wait(lock, [&] { return release; });
        }
        PreparedShader result;
        result.source = input.source;
        return result;
    });
    ShaderPreparationInput first;
    first.source = "first";
    const auto old = worker.submit({ first });
    {
        auto lock = std::unique_lock(mutex);
        EXPECT_TRUE(condition.wait_for(lock, 5s, [&] { return started; }));
    }
    ShaderPreparationInput middle;
    middle.source = "middle";
    const auto superseded = worker.submit({ middle });
    ShaderPreparationInput last;
    last.source = "last";
    const auto current = worker.submit({ last });
    EXPECT_FALSE(worker.waitFor(old, 0ms).has_value());
    EXPECT_FALSE(worker.waitFor(superseded, 0ms).has_value());
    {
        const auto lock = std::lock_guard(mutex);
        release = true;
    }
    condition.notify_all();
    const auto result = worker.waitFor(current, 5s);
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->shaders.size(), 1u);
    EXPECT_EQ(result->shaders[0].source, "last");
    EXPECT_EQ(calls, 2);
}

TEST(ShaderPreparationWorker, ReportsExceptionsAndCanStopWhenIdle)
{
    ShaderPreparationWorker worker([](const auto&) -> PreparedShader { throw std::runtime_error("failure"); });
    const auto generation = worker.submit({ ShaderPreparationInput {} });
    const auto result = worker.waitFor(generation, 5s);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->error, "failure");
    EXPECT_GE(result->duration, 0.0);
}

TEST(ShaderPreparationWorker, PreservesPreparationFailure)
{
    ShaderPreparationWorker worker([](const auto&)
    {
        PreparedShader result;
        result.error = "invalid shader";
        return result;
    });
    const auto generation = worker.submit({ ShaderPreparationInput {} });
    const auto result = worker.waitFor(generation, 5s);
    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->shaders.size(), 1u);
    EXPECT_EQ(result->shaders[0].error, "invalid shader");
}

TEST(ShaderPreparationWorker, JoinsRunningPreparationDuringShutdown)
{
    std::promise<void> entered;
    std::promise<void> release;
    auto released = release.get_future().share();
    auto worker = std::make_unique<ShaderPreparationWorker>([&](const auto&)
    {
        entered.set_value();
        released.wait();
        return PreparedShader {};
    });
    worker->submit({ ShaderPreparationInput {} });
    const auto started = entered.get_future().wait_for(5s);
    EXPECT_EQ(started, std::future_status::ready);
    auto shutdown = std::async(std::launch::async, [owned = std::move(worker)]() mutable { owned.reset(); });
    release.set_value();
    EXPECT_EQ(shutdown.wait_for(5s), std::future_status::ready);
}

TEST(ShaderPreparationWorker, InvalidationRejectsCompletedResults)
{
    ShaderPreparationWorker worker([](const auto&)
    {
        return PreparedShader {};
    });
    const auto generation = worker.submit({ ShaderPreparationInput {} });
    auto result = worker.waitFor(generation, 5s);
    ASSERT_TRUE(result.has_value());
    worker.invalidate();
    EXPECT_FALSE(worker.waitFor(generation, 0ms).has_value());
    const auto next = worker.submit({ ShaderPreparationInput {} });
    EXPECT_GT(next, generation);
    EXPECT_TRUE(worker.waitFor(next, 5s).has_value());
}
