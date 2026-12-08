#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <sstream>
#include <vector>

#include "Audio/AudioConfig.hpp"

#include "ProjectIntegration.hpp"


static ::testing::AssertionResult checkPcm(const std::vector<float>& samples,
    const std::function<float(std::size_t, int)>& expected)
{
    if (samples.empty() || samples.size() % Ftoy::Audio::channelCount != 0)
        return ::testing::AssertionFailure() << "Empty or incomplete stereo PCM";
    auto first = samples.size();
    auto maxError = 0.0f;
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto error = std::isfinite(samples[i]) ?
            std::abs(samples[i] - expected(i / Ftoy::Audio::channelCount, i % Ftoy::Audio::channelCount)) :
            std::numeric_limits<float>::infinity();
        maxError = std::max(maxError, error);
        if (error > 0.00001f && first == samples.size())
            first = i;
    }
    if (first != samples.size())
        return ::testing::AssertionFailure() << "First mismatch sample " << first / Ftoy::Audio::channelCount
            << " channel " << first % Ftoy::Audio::channelCount << ": expected "
            << expected(first / Ftoy::Audio::channelCount, first % Ftoy::Audio::channelCount) << ", actual " << samples[first]
            << "; max error " << maxError;
    return ::testing::AssertionSuccess();
}

TEST(SoundProjectTest, AnalyticStereoIndexAndTime)
{
    auto samples = std::vector<float> {};
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 4;
    run.height = 2;
    run.frames = 400;
    run.audioFramesPerFrame = 1;
    run.audioSamples = &samples;
    static_cast<void>(integration::runProject("sound_analytic/project.json", run));
    EXPECT_TRUE(checkPcm(samples, [](const std::size_t sample, const int channel)
    {
        return channel == 0 ? static_cast<float>(sample) / 16384.0f :
            static_cast<float>(sample) / Ftoy::Audio::sampleRate * 4.0f;
    }));
}

TEST(SoundProjectTest, BufferKeyboardAndMouseUseCurrentFrameInputs)
{
    auto samples = std::vector<float> {};
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 4;
    run.height = 2;
    run.frames = 400;
    run.input.mouseX = 2;
    run.input.mouseY = 1;
    run.input.clicked = true;
    run.input.mouseDown = true;
    run.keyboard[65] = 255;
    run.audioFramesPerFrame = 1;
    run.audioSamples = &samples;
    static_cast<void>(integration::runProject("sound_inputs/project.json", run));
    EXPECT_TRUE(checkPcm(samples, [](const std::size_t, const int channel)
    {
        return channel == 0 ? 0.25f : 0.5f + 2.0f / Ftoy::Audio::textureWidth;
    }));
}

TEST(SoundProjectTest, UnderrunSilenceAdvancesAbsoluteSampleIndex)
{
    auto samples = std::vector<float> {};
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 4;
    run.height = 2;
    run.frames = 400;
    run.audioFramesPerFrame = 1;
    run.audioUnderrunAtFrame = 100;
    run.audioUnderrunFrames = 5000;
    run.audioSamples = &samples;
    static_cast<void>(integration::runProject("sound_analytic/project.json", run));
    auto firstSilent = samples.size() / Ftoy::Audio::channelCount;
    auto firstRecovered = samples.size() / Ftoy::Audio::channelCount;
    for (std::size_t i = 2; i < samples.size(); i += 2)
    {
        if (samples[i] == 0.0f && samples[i + 1] == 0.0f)
            firstSilent = std::min(firstSilent, i / Ftoy::Audio::channelCount);
        else if (firstSilent < samples.size() / Ftoy::Audio::channelCount &&
                 firstRecovered == samples.size() / Ftoy::Audio::channelCount)
            firstRecovered = i / Ftoy::Audio::channelCount;
    }
    ASSERT_LT(firstSilent, firstRecovered);
    ASSERT_LT(firstRecovered, samples.size() / Ftoy::Audio::channelCount);
    EXPECT_TRUE(checkPcm(samples, [firstSilent, firstRecovered](const std::size_t sample, const int channel)
    {
        if (sample >= firstSilent && sample < firstRecovered)
            return 0.0f;
        return channel == 0 ? static_cast<float>(sample) / 16384.0f :
            static_cast<float>(sample) / Ftoy::Audio::sampleRate * 4.0f;
    }));
}

TEST(SoundProjectTest, GeneratedVolumeIsAvailableToSoundInCurrentFrame)
{
    auto samples = std::vector<float> {};
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 4;
    run.height = 2;
    run.frames = 40;
    run.audioFramesPerFrame = 1;
    run.audioSamples = &samples;
    static_cast<void>(integration::runProject("volume_sound/project.json", run));
    EXPECT_TRUE(checkPcm(samples, [](const std::size_t, const int) { return 0.375f; }));
}
