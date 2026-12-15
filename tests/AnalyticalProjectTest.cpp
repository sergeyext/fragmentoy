#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "ProjectIntegration.hpp"
using integration::ProjectTest;


static unsigned char component(const double value)
{
    return static_cast<unsigned char>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

static integration::Image spatialReference(const int width, const int height)
{
    integration::Image expected {width, height, {}};
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const std::array<unsigned char, 4> pixel {
                component((x + 0.5) / width),
                component((height - y - 0.5) / height),
                component(width / 32.0 + height / 256.0),
                255
            };
            expected.pixels.insert(expected.pixels.end(), pixel.begin(), pixel.end());
        }
    }
    return expected;
}

static integration::Image feedbackReference(const int width, const int height, const int frames)
{
    integration::Image expected {width, height, {}};
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            // Each pixel is an independent scalar recurrence in units of 1/256.
            // Earlier buffers consume this frame; self and forward links consume the previous frame.
            const auto seed = static_cast<double>(x + 2 * (height - 1 - y) + 1);
            double a = 0, b = 0, c = 0, d = 0;
            for (int frame = 0; frame < frames; ++frame)
            {
                const auto nextA = a + d / 4 + seed;
                const auto nextB = nextA + b / 4 + 1;
                const auto nextC = nextB + c / 4 + 1;
                const auto nextD = nextC + d / 4 + 1;
                a = nextA;
                b = nextB;
                c = nextC;
                d = nextD;
            }
            const std::array<unsigned char, 4> pixel {
                component(d / 256), component(a / 256), component(c / 256), 255
            };
            expected.pixels.insert(expected.pixels.end(), pixel.begin(), pixel.end());
        }
    }
    return expected;
}

static integration::Image timingReference(const int frame, const double delta)
{
    constexpr int width = 6;
    constexpr int height = 2;
    integration::Image expected {width, height, {}};
    const auto elapsed = frame * delta;
    const auto frameDelta = frame == 0 ? 1.0 / 60.0 : delta;
    const auto rate = frame == 0 ? 60.0 : 1.0 / delta;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const std::array<unsigned char, 4> pixel = x % 2 == 0
                ? std::array<unsigned char, 4> {component(frame / 16.0), component(elapsed / 2),
                    component(frameDelta * 4), 255}
                : std::array<unsigned char, 4> {component(rate / 64), component(8.0 / 16),
                    component(16.0 / 32), 255};
            expected.pixels.insert(expected.pixels.end(), pixel.begin(), pixel.end());
        }
    }
    return expected;
}

TEST_F(ProjectTest, SpatialImageUsesRequestedViewportAndOrientation)
{
    for (const auto [width, height] : {std::pair {7, 3}, std::pair {5, 9}})
    {
        Ftoy::App::AutomatedRun run;
        run.width = width;
        run.height = height;
        run.frames = 1;
        const auto actual = integration::runProject("spatial/project.json", run);
        EXPECT_TRUE(integration::compareProjectImage(run, actual, spatialReference(width, height), 1));
    }
}

TEST_F(ProjectTest, BuffersFollowFeedbackAndPassOrderAcrossFreshRuns)
{
    Ftoy::App::AutomatedRun run;
    run.width = 7;
    run.height = 3;
    // One component of tolerance accounts for RGBA8 rounding and half-float buffer storage.
    for (const auto frames : {1, 2, 5, 5, 1})
    {
        run.frames = frames;
        const auto actual = integration::runProject("feedback/project.json", run);
        EXPECT_TRUE(integration::compareProjectImage(run, actual,
            feedbackReference(run.width, run.height, frames), 1));
    }
}

TEST_F(ProjectTest, PlaybackUniformsUseFirstFrameConventionAndFixedDelta)
{
    Ftoy::App::AutomatedRun run;
    run.width = 6;
    run.height = 2;
    run.delta = 0.125;
    run.date = {2026, 8, 16, 128};
    for (const auto frames : {1, 2, 5})
    {
        run.frames = frames;
        const auto actual = integration::runProject("timing/project.json", run);
        EXPECT_TRUE(integration::compareProjectImage(run, actual, timingReference(frames - 1, run.delta), 1));
    }
}

static integration::Image volumeAnalyticReference()
{
    integration::Image expected {8, 1, {}};
    for (int i = 0; i < expected.width; ++i)
        expected.pixels.insert(expected.pixels.end(), {255, 0, 0, 255});
    return expected;
}

static integration::Image volumeFeedbackReference(const int frames)
{
    double low = 0.0, high = 0.0;
    double a = 0.0, d = 0.0, cube = 0.0;
    for (int frame = 0; frame < frames; ++frame)
    {
        a = low + 1.0 / 32.0;
        d = a + 1.5 * low + 3.0 / 32.0;
        cube = d + low;
        const auto nextLow = (high + d + cube) / 8.0 + 1.0 / 64.0;
        const auto nextHigh = (low + d + cube) / 8.0 + 2.0 / 64.0;
        low = nextLow;
        high = nextHigh;
    }
    integration::Image expected {5, 1, {}};
    for (const auto value : {low, high, a, d, cube})
        expected.pixels.insert(expected.pixels.end(), {component(value), 0, 0, 255});
    return expected;
}

TEST_F(ProjectTest, GeneratedVolumeAnalyticValuesAndSampling)
{
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 8;
    run.height = 1;
    for (const auto frames : {1, 3})
    {
        run.frames = frames;
        const auto actual = integration::runProject("volume_analytic/project.json", run);
        EXPECT_TRUE(integration::compareProjectImage(run, actual, volumeAnalyticReference(), 0));
    }
}

TEST_F(ProjectTest, GeneratedVolumeFeedbackAndPassOrder)
{
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 5;
    run.height = 1;
    for (const auto frames : {1, 2, 3, 4})
    {
        run.frames = frames;
        const auto actual = integration::runProject("volume_feedback/project.json", run);
        // Cube A uses half precision; permit one RGBA8 step for its rounding.
        EXPECT_TRUE(integration::compareProjectImage(run, actual, volumeFeedbackReference(frames), 1));
    }
}

TEST_F(ProjectTest, GeneratedVolumeLifecyclePreservesOrResetsHistory)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-volume-integration-lifecycle";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const auto fixture = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "volume_feedback";
    for (const auto& entry : std::filesystem::directory_iterator(fixture))
        if (entry.is_regular_file())
            std::filesystem::copy_file(entry.path(), directory / entry.path().filename());
    auto images = std::vector<integration::Image> {};
    auto originalSource = std::string {};
    auto run = Ftoy::App::AutomatedRun {};
    run.width = 5;
    run.height = 1;
    run.frames = 8;
    run.frameImages = &images;
    run.frameActions.resize(run.frames);
    run.frameActions[1].togglePause = true;
    run.frameActions[2].resumeOneFrame = true;
    run.frameActions[3].edit = [&](Ftoy::App::ProjectSession& session)
    {
        auto& volume = session.getProject().volumeA;
        ASSERT_TRUE(volume);
        originalSource = volume->source;
        volume->source += "\ninvalid syntax";
    };
    run.frameActions[3].compile = true;
    run.frameActions[3].expectCompileFailure = true;
    run.frameActions[3].resumeOneFrame = true;
    run.frameActions[4].edit = [&](Ftoy::App::ProjectSession& session)
    {
        auto& volume = session.getProject().volumeA;
        ASSERT_TRUE(volume);
        volume->source = originalSource;
    };
    run.frameActions[4].compile = true;
    run.frameActions[4].restart = true;
    run.frameActions[4].resumeOneFrame = true;
    run.frameActions[5].width = 6;
    run.frameActions[5].height = 1;
    run.frameActions[5].resumeOneFrame = true;
    run.frameActions[6].edit = [](Ftoy::App::ProjectSession& session)
    {
        const auto saved = session.getProject();
        ASSERT_TRUE(saved.volumeA);
        session.removePass("volumeA");
        Ftoy::App::addPass(session.getProject(), "volumeA", "", "", "", saved.volumeA->source);
        session.getProject() = saved;
    };
    run.frameActions[6].compile = true;
    run.frameActions[6].resumeOneFrame = true;
    run.frameActions[7].edit = [&](Ftoy::App::ProjectSession& session)
    {
        session.save(directory / "copy.json");
    };
    run.frameActions[7].reload = true;
    run.projectPath = directory / "project.json";
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(images.size(), 8u);
    const auto check = [&](const std::size_t index, const int frameCount, const int width)
    {
        auto expected = volumeFeedbackReference(frameCount);
        if (width == 6)
        {
            expected.width = 6;
            const auto last = std::array<unsigned char, 4> {expected.pixels[16], expected.pixels[17],
                expected.pixels[18], expected.pixels[19]};
            expected.pixels.insert(expected.pixels.end(), last.begin(), last.end());
        }
        auto config = run;
        config.width = width;
        config.frames = frameCount;
        EXPECT_TRUE(integration::compareProjectImage(config, images[index], expected, 1)) << "frame " << index;
    };
    check(0, 1, 5);
    check(1, 1, 5);
    check(2, 2, 5);
    check(3, 3, 5);
    check(4, 1, 5);
    check(5, 2, 6);
    check(6, 1, 6);
    check(7, 1, 6);
    std::filesystem::remove_all(directory);
}
