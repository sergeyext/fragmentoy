#include <chrono>

#include <gtest/gtest.h>

#include "Render/FrameTimeAverage.hpp"


using Ftoy::Render::FrameTimeAverage;
using namespace std::chrono_literals;

TEST(FrameTimeAverageTest, AveragesDurationsRatherThanInstantaneousFps)
{
    FrameTimeAverage average;
    const auto start = FrameTimeAverage::Clock::time_point{};
    EXPECT_FALSE(average.getMilliseconds().has_value());
    average.add(0, start);
    EXPECT_FALSE(average.getMilliseconds().has_value());
    average.add(10'125'000, start);
    ASSERT_TRUE(average.getMilliseconds().has_value());
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 10.125);
    average.add(20'375'000, start + 250ms);
    average.update(start + 499ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 10.125);
    average.update(start + 500ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 15.25);
}

TEST(FrameTimeAverageTest, SlowFramesPublishImmediatelyAndKeepFractionalPrecision)
{
    FrameTimeAverage average;
    const auto start = FrameTimeAverage::Clock::time_point{};
    average.add(400'500'000, start);
    ASSERT_TRUE(average.getMilliseconds().has_value());
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 400.5);
    average.add(600'250'000, start + 100ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 600.25);
    average.add(800'125'000, start + 200ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 800.125);
    average.add(400'250'000, start + 300ms);
    average.update(start + 799ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 800.125);
    average.update(start + 800ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 400.25);
}

TEST(FrameTimeAverageTest, FractionalSamplesAndConsecutiveWindowsUseMeanDuration)
{
    FrameTimeAverage average;
    const auto start = FrameTimeAverage::Clock::time_point {};
    average.update(start + 500ms);
    average.add(0, start);
    EXPECT_FALSE(average.getMilliseconds());
    average.add(125'000, start);
    average.add(375'000, start);
    average.add(1'000'000, start);
    ASSERT_TRUE(average.getMilliseconds());
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.125);
    average.update(start + 499ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.125);
    average.update(start + 500ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.5);
    average.add(100'000'001, start + 501ms);
    average.add(300'000'001, start + 501ms);
    average.update(start + 1000ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.5);
    average.update(start + 1001ms);
    EXPECT_NEAR(*average.getMilliseconds(), 200.000001, 0.0000001);
}

TEST(FrameTimeAverageTest, BoundaryAndResetDiscardPendingSamples)
{
    FrameTimeAverage average;
    const auto start = FrameTimeAverage::Clock::time_point {};
    average.add(600'125'000, start);
    ASSERT_TRUE(average.getMilliseconds());
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 600.125);
    average.add(500'000'000, start + 1ms);
    average.add(400'750'000, start + 1ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 600.125);
    average.update(start + 501ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 450.375);
    average.add(40'000'000, start + 502ms);
    average = {};
    EXPECT_FALSE(average.getMilliseconds());
    average.update(start + 2s);
    EXPECT_FALSE(average.getMilliseconds());
    average.add(1, start + 2s);
    ASSERT_TRUE(average.getMilliseconds());
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.000001);
    average.update(start + 2500ms);
    EXPECT_DOUBLE_EQ(*average.getMilliseconds(), 0.000001);
}
