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
