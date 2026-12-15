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
