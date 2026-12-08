#include <cmath>
#include <filesystem>
#include <stdexcept>

#include <gtest/gtest.h>

#include "app/Application.hpp"

static app::AutomatedRun configuration()
{
    app::AutomatedRun run;
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "smoke/project.json";
    run.width = 7;
    run.height = 3;
    run.frames = 1;
    run.delta = 0.125;
    return run;
}

static void checkImage(const render::CapturedImage& image, const int frame)
{
    ASSERT_EQ(image.width, 7);
    ASSERT_EQ(image.height, 3);
    ASSERT_EQ(image.pixels.size(), 7u * 3u * 4u);
    const auto red = static_cast<int>(std::round(frame * 255.0 / 16.0));
    const auto green = static_cast<int>(std::round(frame * 0.125 * 255.0));
    const auto blue = frame == 0 ? 4 : 32;
    for (std::size_t i = 0; i < image.pixels.size(); i += 4)
    {
        EXPECT_NEAR(image.pixels[i], red, 1);
        EXPECT_NEAR(image.pixels[i + 1], green, 1);
        EXPECT_NEAR(image.pixels[i + 2], blue, 1);
        EXPECT_EQ(image.pixels[i + 3], 255);
    }
}

TEST(AutomatedApplicationTest, RendersExactFramesAndResetsAcrossRuns)
{
    auto run = configuration();
    checkImage(app::runAutomated(run), 0);
    run.frames = 3;
    checkImage(app::runAutomated(run), 2);
    checkImage(app::runAutomated(run), 2);
    run.frames = 1;
    checkImage(app::runAutomated(run), 0);
}

TEST(AutomatedApplicationTest, ReportsInvalidProjectAndShader)
{
    auto run = configuration();
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "missing.json";
    EXPECT_THROW(app::runAutomated(run), std::exception);
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "invalid_shader/project.json";
    EXPECT_THROW(app::runAutomated(run), std::runtime_error);
    run.frames = 0;
    EXPECT_THROW(app::runAutomated(run), std::invalid_argument);
}

TEST(AutomatedApplicationTest, UsesFixedDateMouseKeyboardAndFrameRate)
{
    auto run = configuration();
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "inputs/project.json";
    run.width = 4;
    run.height = 1;
    const auto neutral = app::runAutomated(run);
    ASSERT_EQ(neutral.pixels.size(), 16u);
    for (std::size_t i = 0; i < 12; ++i)
        EXPECT_EQ(neutral.pixels[i], i % 4 == 3 ? 255 : 0);
    EXPECT_NEAR(neutral.pixels[12], 239, 1);

    run.date = {2026, 8, 16, 128};
    run.input.mouseX = 2;
    run.input.mouseY = 1;
    run.input.clicked = true;
    run.input.mouseDown = true;
    run.keyboard[65] = 255;
    run.keyboard[256 + 65] = 255;
    run.keyboard[512 + 65] = 255;
    auto configured = app::runAutomated(run);
    ASSERT_EQ(configured.pixels.size(), 16u);
    for (std::size_t i = 0; i < 3; ++i)
        EXPECT_NEAR(configured.pixels[i], 128, 1);
    EXPECT_NEAR(configured.pixels[4], 64, 1);
    EXPECT_NEAR(configured.pixels[5], 32, 1);
    EXPECT_NEAR(configured.pixels[6], 64, 1);
    EXPECT_EQ(configured.pixels[8], 255);
    EXPECT_EQ(configured.pixels[9], 255);
    EXPECT_EQ(configured.pixels[10], 255);
    run.frames = 2;
    configured = app::runAutomated(run);
    EXPECT_EQ(configured.pixels[8], 255);
    EXPECT_EQ(configured.pixels[9], 0);
    EXPECT_EQ(configured.pixels[10], 255);
    EXPECT_NEAR(configured.pixels[12], 32, 1);
}
