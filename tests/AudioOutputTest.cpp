#include <array>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "audio/AudioConfig.hpp"
#include "audio/AudioOutput.hpp"


TEST(AudioOutputTest, StereoPartialReadsUnderrunAndPause)
{
    audio::AudioOutput output;
    output.startDeterministic();
    const std::array samples { 0.1f, -0.1f, 0.2f, -0.2f, 0.3f, -0.3f };
    ASSERT_EQ(output.enqueue(0, samples), 3u);
    std::array<float, 4> first {};
    output.consumeDeterministic(first);
    EXPECT_EQ(first, (std::array { 0.1f, -0.1f, 0.2f, -0.2f }));
    EXPECT_EQ(output.getPlaybackCursor(), 2u);
    ASSERT_TRUE(output.pause());
    std::array<float, 4> paused { 1, 1, 1, 1 };
    output.consumeDeterministic(paused);
    EXPECT_EQ(paused, (std::array { 0.0f, 0.0f, 0.0f, 0.0f }));
    EXPECT_EQ(output.getPlaybackCursor(), 2u);
    ASSERT_TRUE(output.resume());
    std::array<float, 6> rest {};
    output.consumeDeterministic(rest);
    EXPECT_EQ(rest, (std::array { 0.3f, -0.3f, 0.0f, 0.0f, 0.0f, 0.0f }));
    EXPECT_EQ(output.getPlaybackCursor(), 5u);
    output.consumeDeterministic(rest);
    EXPECT_EQ(output.getPlaybackCursor(), 8u);
}

TEST(AudioOutputTest, DiscardsStalePrefixAndRetainsFutureFrames)
{
    audio::AudioOutput output;
    output.startDeterministic();
    std::array<float, 4> silence {};
    output.consumeDeterministic(silence);
    const std::array samples { 0.1f, -0.1f, 0.2f, -0.2f, 0.3f, -0.3f, 0.4f, -0.4f };
    ASSERT_EQ(output.enqueue(0, samples), 4u);
    std::array<float, 4> trimmed {};
    output.consumeDeterministic(trimmed);
    EXPECT_EQ(trimmed, (std::array { 0.3f, -0.3f, 0.4f, -0.4f }));
    ASSERT_EQ(output.enqueue(7, std::span(samples).first(4)), 2u);
    std::array<float, 4> gap {};
    output.consumeDeterministic(gap);
    EXPECT_EQ(gap, (std::array { 0.0f, 0.0f, 0.0f, 0.0f }));
    EXPECT_EQ(output.getQueuedFrames(), 2u);
    output.consumeDeterministic(gap);
    EXPECT_EQ(gap, (std::array { 0.0f, 0.0f, 0.1f, -0.1f }));
    EXPECT_EQ(output.getQueuedFrames(), 1u);
}

TEST(AudioOutputTest, CallbackRechecksIndicesAfterProducerDecision)
{
    audio::AudioOutput output;
    output.startDeterministic();
    const auto producerCursor = output.getPlaybackCursor();
    std::array<float, 4> silence {};
    output.consumeDeterministic(silence);
    const std::array late { 0.2f, -0.2f, 0.3f, -0.3f, 0.4f, -0.4f };
    ASSERT_EQ(output.enqueue(producerCursor, late), 3u);
    output.consumeDeterministic(silence);
    EXPECT_EQ(silence, (std::array { 0.4f, -0.4f, 0.0f, 0.0f }));
    EXPECT_EQ(output.getPlaybackCursor(), 4u);
}

TEST(AudioOutputTest, DiscardsFullyExpiredBlocksAndAcceptsShortWrites)
{
    audio::AudioOutput output;
    output.startDeterministic();
    const std::array old { 0.1f, -0.1f, 0.2f, -0.2f };
    ASSERT_EQ(output.enqueue(0, old), 2u);
    auto skipped = std::vector<float>(6, 0.0f);
    output.consumeDeterministic(skipped);
    ASSERT_EQ(output.enqueue(2, old), 2u);
    auto late = std::vector<float>(8, 0.0f);
    output.consumeDeterministic(late);
    EXPECT_EQ(late, (std::vector<float> { 0.2f, -0.2f, 0, 0, 0, 0, 0, 0 }));
    ASSERT_EQ(output.enqueue(4, old), 2u);
    output.consumeDeterministic(late);
    EXPECT_EQ(late, std::vector<float>(8, 0.0f));
    EXPECT_EQ(output.getQueuedFrames(), 0u);

    const auto full = std::vector<float>((audio::queueCapacityFrames + 2) * audio::channelCount, 0.5f);
    EXPECT_EQ(output.enqueue(11, full), audio::queueCapacityFrames);
    EXPECT_EQ(output.getQueuedFrames(), audio::queueCapacityFrames);
}

TEST(AudioOutputTest, FullQueueWraparoundAndRestart)
{
    audio::AudioOutput output;
    output.startDeterministic();
    const auto full = std::vector<float>(audio::queueCapacityFrames * audio::channelCount, 0.5f);
    ASSERT_EQ(output.enqueue(0, full), audio::queueCapacityFrames);
    EXPECT_EQ(output.enqueue(audio::queueCapacityFrames, std::span(full).first(2)), 0u);
    auto consumed = std::vector<float>((audio::queueCapacityFrames - 2) * audio::channelCount);
    output.consumeDeterministic(consumed);
    EXPECT_EQ(consumed.front(), 0.5f);
    const std::array tail { 0.7f, -0.7f, 0.8f, -0.8f, 0.9f, -0.9f };
    ASSERT_EQ(output.enqueue(audio::queueCapacityFrames, tail), 3u);
    std::array<float, 10> wrapped {};
    output.consumeDeterministic(wrapped);
    EXPECT_EQ(wrapped, (std::array { 0.5f, 0.5f, 0.5f, 0.5f, 0.7f, -0.7f, 0.8f, -0.8f, 0.9f, -0.9f }));
    ASSERT_EQ(output.enqueue(audio::queueCapacityFrames + 3, tail), 3u);
    ASSERT_TRUE(output.restart());
    EXPECT_EQ(output.getPlaybackCursor(), 0u);
    EXPECT_EQ(output.getQueuedFrames(), 0u);
    ASSERT_EQ(output.enqueue(0, tail), 3u);
    std::array<float, 6> after {};
    output.consumeDeterministic(after);
    EXPECT_EQ(after, tail);
}

TEST(AudioOutputTest, RejectsInvalidInputAndSanitizesSamples)
{
    audio::AudioOutput output;
    EXPECT_FALSE(output.resume());
    output.startDeterministic();
    const std::array samples { 2.0f, -2.0f, std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN() };
    EXPECT_THROW(static_cast<void>(output.enqueue(0, std::span(samples).first(1))), std::invalid_argument);
    ASSERT_EQ(output.enqueue(0, samples), 2u);
    EXPECT_THROW(static_cast<void>(output.enqueue(1, samples)), std::invalid_argument);
    std::array<float, 4> pcm {};
    output.consumeDeterministic(pcm);
    EXPECT_EQ(pcm, (std::array { 1.0f, -1.0f, 0.0f, 0.0f }));
}
