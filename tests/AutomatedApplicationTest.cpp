#include <cmath>
#include <filesystem>
#include <stdexcept>

#include <gtest/gtest.h>

#include "App/Application.hpp"
#include "Project/ProjectFile.hpp"

static Ftoy::App::AutomatedRun configuration()
{
    Ftoy::App::AutomatedRun run;
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "smoke/project.json";
    run.width = 7;
    run.height = 3;
    run.frames = 1;
    run.delta = 0.125;
    return run;
}

static void checkImage(const Ftoy::Render::CapturedImage& image, const int frame)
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
    checkImage(Ftoy::App::runAutomated(run), 0);
    run.frames = 3;
    checkImage(Ftoy::App::runAutomated(run), 2);
    checkImage(Ftoy::App::runAutomated(run), 2);
    run.frames = 1;
    checkImage(Ftoy::App::runAutomated(run), 0);
}

TEST(AutomatedApplicationTest, ReportsInvalidProjectAndShader)
{
    auto run = configuration();
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "missing.json";
    EXPECT_THROW(Ftoy::App::runAutomated(run), std::exception);
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "invalid_shader/project.json";
    EXPECT_THROW(Ftoy::App::runAutomated(run), std::runtime_error);
    run.frames = 0;
    EXPECT_THROW(Ftoy::App::runAutomated(run), std::invalid_argument);
}

TEST(AutomatedApplicationTest, UsesFixedDateMouseKeyboardAndFrameRate)
{
    auto run = configuration();
    run.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "inputs/project.json";
    run.width = 4;
    run.height = 1;
    const auto neutral = Ftoy::App::runAutomated(run);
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
    auto configured = Ftoy::App::runAutomated(run);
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
    configured = Ftoy::App::runAutomated(run);
    EXPECT_EQ(configured.pixels[8], 255);
    EXPECT_EQ(configured.pixels[9], 0);
    EXPECT_EQ(configured.pixels[10], 255);
    EXPECT_NEAR(configured.pixels[12], 32, 1);
}

TEST(AutomatedApplicationTest, ConsumesSoundThroughTheFrameLifecycleWithoutADevice)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-sound";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 0, 1); }";
    project.sound.emplace().source =
        "vec2 mainSound(int samp, float time) { return vec2(float(samp) / 16384.0, 0.25); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 500;
    run.audioFramesPerFrame = 1;
    auto samples = std::vector<float> {};
    run.audioSamples = &samples;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_GE(samples.size(), 4u);
    for (std::size_t i = 0; i < samples.size() / 2; ++i)
    {
        EXPECT_FLOAT_EQ(samples[2 * i], static_cast<float>(i) / 16384.0f);
        EXPECT_FLOAT_EQ(samples[2 * i + 1], 0.25f);
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, OpeningAnotherProjectResetsSoundThroughTheFrameLifecycle)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-sound-replace";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 0, 1); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.25); }";
    Ftoy::Project::saveProject(directory / "first/project.json", project);
    project.sound->source = "vec2 mainSound(int samp, float time) { return vec2(0.75); }";
    Ftoy::Project::saveProject(directory / "second/project.json", project);
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 250;
    run.frames = 500;
    run.audioFramesPerFrame = 1;
    auto samples = std::vector<float> {};
    run.audioSamples = &samples;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_FALSE(samples.empty());
    auto foundFirst = false;
    auto foundSecond = false;
    for (const auto sample : samples)
    {
        if (sample == 0.25f)
        {
            EXPECT_FALSE(foundSecond);
            foundFirst = true;
        }
        else
        {
            EXPECT_FLOAT_EQ(sample, 0.75f);
            foundSecond = true;
        }
    }
    EXPECT_TRUE(foundFirst);
    EXPECT_TRUE(foundSecond);
    std::filesystem::remove_all(directory);
}
