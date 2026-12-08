#include <array>

#include <gtest/gtest.h>

#include "App/SoundSchedule.hpp"
#include "Audio/AudioConfig.hpp"


TEST(SoundScheduleTest, CountsOnlyFutureSamplesAndRoundsUp)
{
    const std::array ranges { Ftoy::App::SoundRange { 100, 1124 }, Ftoy::App::SoundRange { 2000, 3024 } };
    const auto plan = Ftoy::App::planSound(500, 3024, ranges, 2048, 2);
    EXPECT_EQ(plan.firstSample, 3024u);
    EXPECT_EQ(plan.blockCount, 2u);
}

TEST(SoundScheduleTest, PhysicalCapacityAndSlotsLimitSubmission)
{
    const std::array<Ftoy::App::SoundRange, 0> ranges {};
    EXPECT_EQ(Ftoy::App::planSound(3000, 1024, ranges, 0, 0).firstSample, 3000u);
    EXPECT_EQ(Ftoy::App::planSound(3000, 1024, ranges, 0, 0).blockCount, 3u);
    EXPECT_EQ(Ftoy::App::planSound(0, 0, ranges, Ftoy::Audio::queueCapacityFrames, 0).blockCount, 0u);
    EXPECT_EQ(Ftoy::App::planSound(0, 0, ranges, 0, Ftoy::Audio::readbackSlotCount).blockCount, 0u);
}

TEST(SoundScheduleTest, RejectsSampleBlocksCrossingGlslIntLimit)
{
    const std::array<Ftoy::App::SoundRange, 0> ranges {};
    EXPECT_EQ(Ftoy::App::planSound(2147483000u, 0, ranges, 0, 0).blockCount, 0u);
}

TEST(SoundScheduleTest, ExpiredRangesAndReservationsAreCountedSeparately)
{
    const std::array ranges { Ftoy::App::SoundRange { 0, 1024 }, Ftoy::App::SoundRange { 1024, 2048 } };
    const auto expired = Ftoy::App::planSound(5000, 2048, ranges, 2000, 2);
    EXPECT_EQ(expired.firstSample, 5000u);
    EXPECT_EQ(expired.blockCount, 2u);
    const auto partial = Ftoy::App::planSound(1500, 2048, ranges, 1000, 1);
    EXPECT_EQ(partial.firstSample, 2048u);
    EXPECT_EQ(partial.blockCount, 3u);
    const std::array filled { Ftoy::App::SoundRange { 10, 3082 } };
    EXPECT_EQ(Ftoy::App::planSound(10, 3082, filled, 3072, 0).blockCount, 0u);
}

TEST(SoundScheduleTest, ExactIndexBoundaryLimitsTheNumberOfBlocks)
{
    const std::array<Ftoy::App::SoundRange, 0> ranges {};
    EXPECT_EQ(Ftoy::App::planSound(2147481600u, 0, ranges, 0, 0).blockCount, 2u);
    EXPECT_EQ(Ftoy::App::planSound(2147481601u, 0, ranges, 0, 0).blockCount, 1u);
}

TEST(SoundScheduleTest, PendingSubmissionsAreNotScheduledTwice)
{
    const std::array ranges { Ftoy::App::SoundRange { 17, 1041 }, Ftoy::App::SoundRange { 1041, 2065 },
        Ftoy::App::SoundRange { 2065, 3089 } };
    const auto first = Ftoy::App::planSound(17, 3089, ranges, 0, 3);
    EXPECT_EQ(first.blockCount, 0u);
    const auto later = Ftoy::App::planSound(1200, 3089, ranges, 0, 3);
    EXPECT_EQ(later.firstSample, 3089u);
    EXPECT_EQ(later.blockCount, 1u);
}
