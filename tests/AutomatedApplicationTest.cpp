#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <semaphore>
#include <stdexcept>

#include <GL/glew.h>
#include <gtest/gtest.h>
#include <imgui.h>

#include "App/Application.hpp"
#include "App/ApplicationSettings.hpp"
#include "Platform/ResourcePaths.hpp"
#include "Project/ProjectFile.hpp"
#include "Project/ProjectPaths.hpp"
#include "Ui/PlaybackMetric.hpp"
#include "Video/VideoDecoder.hpp"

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

struct AutomatedTimerCalls
{
    PFNGLGETQUERYIVPROC getQuery = nullptr;
    PFNGLGENQUERIESPROC generate = nullptr;
    PFNGLDELETEQUERIESPROC remove = nullptr;
    PFNGLBEGINQUERYPROC begin = nullptr;
    PFNGLENDQUERYPROC end = nullptr;
    PFNGLGETQUERYOBJECTIVPROC available = nullptr;
    std::size_t allocations = 0;
    std::size_t deletions = 0;
    std::size_t starts = 0;
    std::size_t ends = 0;
    void install();
    ~AutomatedTimerCalls();
};

static AutomatedTimerCalls* automatedTimerCalls = nullptr;

static void GLAPIENTRY automatedTimerCapability(GLenum, GLenum, GLint* value)
{
    assert(value != nullptr);
    *value = 64;
}

static void GLAPIENTRY automatedTimerGenerate(const GLsizei count, GLuint* ids)
{
    assert(automatedTimerCalls != nullptr);
    assert(ids != nullptr);
    ++automatedTimerCalls->allocations;
    for (auto i = 0; i < count; ++i)
        ids[i] = 1000u + static_cast<GLuint>(i);
}

static void GLAPIENTRY automatedTimerDelete(GLsizei, const GLuint*)
{
    assert(automatedTimerCalls != nullptr);
    ++automatedTimerCalls->deletions;
}

static void GLAPIENTRY automatedTimerBegin(GLenum, GLuint)
{
    assert(automatedTimerCalls != nullptr);
    ++automatedTimerCalls->starts;
}

static void GLAPIENTRY automatedTimerEnd(GLenum)
{
    assert(automatedTimerCalls != nullptr);
    ++automatedTimerCalls->ends;
}

static void GLAPIENTRY automatedTimerAvailable(GLuint, GLenum, GLint* value)
{
    assert(value != nullptr);
    *value = GL_FALSE;
}

void AutomatedTimerCalls::install()
{
    getQuery = __glewGetQueryiv;
    generate = __glewGenQueries;
    remove = __glewDeleteQueries;
    begin = __glewBeginQuery;
    end = __glewEndQuery;
    available = __glewGetQueryObjectiv;
    automatedTimerCalls = this;
    __glewGetQueryiv = automatedTimerCapability;
    __glewGenQueries = automatedTimerGenerate;
    __glewDeleteQueries = automatedTimerDelete;
    __glewBeginQuery = automatedTimerBegin;
    __glewEndQuery = automatedTimerEnd;
    __glewGetQueryObjectiv = automatedTimerAvailable;
}

AutomatedTimerCalls::~AutomatedTimerCalls()
{
    if (automatedTimerCalls != this)
        return;
    __glewGetQueryiv = getQuery;
    __glewGenQueries = generate;
    __glewDeleteQueries = remove;
    __glewBeginQuery = begin;
    __glewEndQuery = end;
    __glewGetQueryObjectiv = available;
    automatedTimerCalls = nullptr;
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

TEST(AutomatedApplicationTest, MetricToggleAndProjectReplacementKeepTimerPoolAndPlayback)
{
    struct ImGuiContextGuard
    {
        ImGuiContext* previous = ImGui::GetCurrentContext();
        ImGuiContext* context = ImGui::CreateContext();
        ImGuiContextGuard()
        {
            ImGui::SetCurrentContext(context);
        }
        ~ImGuiContextGuard()
        {
            ImGui::DestroyContext(context);
            ImGui::SetCurrentContext(previous);
        }
    } imgui;
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-timer-playback-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    Ftoy::Project::Project project;
    project.image.source =
        "void mainImage(out vec4 c, vec2 p) { c = vec4(float(iFrame) / 10.0, 0, 0, 1); }";
    Ftoy::Project::saveProject(root / "first.json", project);
    Ftoy::Project::saveProject(root / "second.json", project);
    AutomatedTimerCalls calls;
    auto run = configuration();
    run.projectPath = root / "first.json";
    run.replacementProjectPath = root / "second.json";
    run.replaceProjectAtFrame = 4;
    run.frames = 6;
    run.frameActions.resize(6);
    run.frameActions[2].togglePause = true;
    run.frameActions[3].togglePause = true;
    run.beforeRenderer = [&] { calls.install(); };
    auto showFrameTime = true;
    ImVec2 point {};
    auto states = std::vector<bool> {};
    for (auto i = 0; i < run.frames; ++i)
    {
        run.frameActions[static_cast<std::size_t>(i)].beforeFrame = [&, i]
        {
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.DisplaySize = {800, 600};
            io.DeltaTime = 1.0f / 60.0f;
            unsigned char* pixels = nullptr;
            int width = 0;
            int height = 0;
            io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
            io.AddMousePosEvent(i == 0 ? -100.0f : point.x, i == 0 ? -100.0f : point.y);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, i == 1 || i == 3);
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({300, 100});
            ImGui::Begin("Metric interaction");
            Ftoy::Ui::drawPlaybackMetric(showFrameTime, 5.0);
            const auto min = ImGui::GetItemRectMin();
            const auto max = ImGui::GetItemRectMax();
            point = {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
            ImGui::End();
            ImGui::Render();
            states.emplace_back(showFrameTime);
        };
    }
    auto frames = std::vector<Ftoy::Render::CapturedImage> {};
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_EQ(states, (std::vector<bool>{true, false, false, true, true, true}));
    ASSERT_EQ(frames.size(), 6u);
    EXPECT_EQ(frames[0].pixels[0], 0);
    EXPECT_NEAR(frames[1].pixels[0], 26, 1);
    EXPECT_EQ(frames[2].pixels[0], frames[1].pixels[0]);
    EXPECT_NEAR(frames[3].pixels[0], 51, 1);
    EXPECT_EQ(frames[4].pixels[0], 0);
    EXPECT_NEAR(frames[5].pixels[0], 26, 1);
    EXPECT_EQ(calls.allocations, 1u);
    EXPECT_EQ(calls.deletions, 1u);
    EXPECT_EQ(calls.starts, calls.ends);
    EXPECT_EQ(calls.starts, 5u);
    std::filesystem::remove_all(root);
}

TEST(AutomatedApplicationTest, VideoFollowsPlaybackPauseAndRestart)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    auto project = Ftoy::Project::Project {};
    project.image.source =
        "void mainImage(out vec4 c, vec2 p) { c = vec4(texture(iChannel1, vec2(0.5)).r, "
        "iChannelResolution[0].x / 640.0, iChannelResolution[0].y / 360.0, 1.0); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    project.buffers[0].emplace();
    project.buffers[0]->source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iChannelTime[0], 0, 0, 1); }";
    project.buffers[0]->channels[0] = project.image.channels[0];
    project.image.channels[1].source = Ftoy::Project::ChannelSource::Buffer;
    project.image.channels[1].buffer = 0;
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 8;
    run.delta = 0.1;
    run.frameActions.resize(8);
    run.frameActions[2].togglePause = true;
    run.frameActions[3].restart = true;
    run.frameActions[4].togglePause = true;
    run.frameActions[6].edit = [](Ftoy::App::ProjectSession& session) { session.getProject().image.source = "invalid"; };
    run.frameActions[6].compile = true;
    run.frameActions[6].expectCompileFailure = true;
    run.frameActions[7].edit = [source = project.image.source](Ftoy::App::ProjectSession& session)
        { session.getProject().image.source = source; };
    run.frameActions[7].compile = true;
    run.frameActions[7].width = 8;
    run.frameActions[7].height = 3;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 8u);
    constexpr std::array<double, 8> times {0, 0.1, 0.1, 0, 0, 0.1, 0.2, 0.3};
    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        ASSERT_GE(frames[i].pixels.size(), 4u);
        EXPECT_NEAR(frames[i].pixels[0], times[i] * 255, 1) << i;
        EXPECT_EQ(frames[i].pixels[1], 255) << i;
        EXPECT_EQ(frames[i].pixels[2], 255) << i;
        EXPECT_EQ(frames[i].pixels[3], 255) << i;
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, PausedProjectPublishesFirstVideoFrameAfterDelayedPreparation)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-delayed";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    Ftoy::Project::saveProject(directory / "first/project.json", project);
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iTime, iChannelTime[0], 1, 1); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    Ftoy::Project::saveProject(directory / "second/project.json", project);

    auto proceed = std::binary_semaphore {0};
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 1;
    run.frames = 4;
    run.delta = 1;
    run.asynchronousVideo = true;
    run.videoInitializing = [&] { proceed.acquire(); };
    run.frameActions.resize(4);
    run.frameActions[1].togglePause = true;
    run.frameActions[2].beforeFrame = [&] { proceed.release(); };
    run.frameActions[2].waitForVideo = true;
    auto frames = std::vector<Ftoy::Render::CapturedImage> {};
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 4u);
    EXPECT_EQ(frames[1].pixels[1], 255);
    for (std::size_t i = 2; i < frames.size(); ++i)
    {
        ASSERT_GE(frames[i].pixels.size(), 4u);
        EXPECT_EQ(frames[i].pixels[0], 0) << i;
        EXPECT_EQ(frames[i].pixels[1], 0) << i;
        EXPECT_EQ(frames[i].pixels[2], 255) << i;
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, DeferredCompileRequestIsRetriedWhenVideoBecomesReady)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-compile-request";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto proceed = std::binary_semaphore {0};
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 3;
    run.asynchronousVideo = true;
    run.videoInitializing = [&] { proceed.acquire(); };
    run.frameActions.resize(3);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 1, 1); }";
        auto patch = Ftoy::App::ChannelPatch {};
        auto source = Ftoy::App::ChannelSourceValue {};
        source.type = Ftoy::Project::ChannelSource::Video;
        source.assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
        patch.source = source;
        session.updateChannel("image", 0, patch);
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[1].expectCompilePending = true;
    run.frameActions[2].beforeFrame = [&] { proceed.release(); };
    run.frameActions[2].waitForVideo = true;
    auto frames = std::vector<Ftoy::Render::CapturedImage> {};
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 3u);
    EXPECT_EQ(frames[1].pixels[1], 255);
    EXPECT_EQ(frames[2].pixels[1], 0);
    EXPECT_EQ(frames[2].pixels[2], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, FailedCompilationRetainsLaterAuthoredVideoWorker)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-retention";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    { std::ofstream file(directory / "invalid.webm"); file << "not a video"; }
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto workerStarts = std::atomic<int> {0};
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 4;
    run.videoInitializing = [&] { ++workerStarts; };
    run.frameActions.resize(4);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        auto& image = session.getProject().image;
        image.source = "invalid shader";
        image.channels[1].source = Ftoy::Project::ChannelSource::Video;
        image.channels[1].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    };
    run.frameActions[1].compile = true;
    run.frameActions[1].expectCompileFailure = true;
    run.frameActions[2].edit = [](Ftoy::App::ProjectSession& session)
    {
        auto& channel = session.getProject().image.channels[0];
        channel.source = Ftoy::Project::ChannelSource::Video;
        channel.assetPath = "invalid.webm";
    };
    run.frameActions[2].compile = true;
    run.frameActions[2].expectCompileFailure = true;
    run.frameActions[3].edit = [source = project.image.source](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.channels[0] = {};
        session.getProject().image.source = source;
    };
    run.frameActions[3].compile = true;
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_EQ(workerStarts.load(), 2);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, VideoPixelsAndOrientationSurviveProjectReplacement)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-replace";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    const std::array<std::string, 2> stems {
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17",
        "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153"};
    auto project = Ftoy::Project::Project {};
    project.image.source =
        "void mainImage(out vec4 c, vec2 p) { c = p.x < 1.0 ? "
        "texelFetch(iChannel0, ivec2(64, 10), 0) : texelFetch(iChannel1, ivec2(64, 10), 0); }";
    for (auto& channel : project.image.channels)
    {
        channel.source = Ftoy::Project::ChannelSource::None;
    }
    for (int i = 0; i < 2; ++i)
    {
        auto& channel = project.image.channels[static_cast<std::size_t>(i)];
        channel.source = Ftoy::Project::ChannelSource::Video;
        channel.flipY = i != 0;
        channel.sampler.filter = Ftoy::Project::ProjectSampler::Filter::Nearest;
    }
    for (std::size_t i = 0; i < stems.size(); ++i)
    {
        project.image.channels[0].assetId = stems[i];
        project.image.channels[1].assetId = stems[i];
        Ftoy::Project::saveProject(directory / (i == 0 ? "first/project.json" : "second/project.json"), project);
    }
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 2;
    run.width = 2;
    run.height = 1;
    run.frames = 4;
    run.delta = 0.1;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 4u);
    const auto resourceRoot = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS).parent_path().parent_path() / "resources/videos";
    for (std::size_t video = 0; video < stems.size(); ++video)
    {
        Ftoy::Video::VideoDecoder decoder(resourceRoot / (stems[video] + (video == 0 ? ".webm" : ".ogv")));
        std::vector<std::uint8_t> decoded(decoder.frameBytes()), selected(decoder.frameBytes());
        Ftoy::Video::VideoFrameInfo info;
        ASSERT_TRUE(decoder.next(selected, info));
        for (int frame = 0; frame < 2; ++frame)
        {
            const auto target = frame * 0.1;
            if (frame > 0)
            {
                while (decoder.next(decoded, info) && info.pts <= target + 1e-6) selected = decoded;
            }
            const auto& actual = frames[video * 2 + static_cast<std::size_t>(frame)].pixels;
            ASSERT_EQ(actual.size(), 8u);
            for (int variant = 0; variant < 2; ++variant)
            {
                const auto row = variant == 0 ? 10 : decoder.height() - 1 - 10;
                const auto offset = (static_cast<std::size_t>(row) * decoder.width() + 64) * 4;
                for (std::size_t component = 0; component < 4; ++component)
                    EXPECT_NEAR(actual[variant * 4 + component], selected[offset + component], 1)
                        << "video " << video << ", frame " << frame << ", variant " << variant;
            }
        }
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, VideoLoopsAtItsDecodedPresentationDuration)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-loop";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const std::string stem = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    const auto source = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS).parent_path().parent_path() /
        "resources/videos" / (stem + ".webm");
    Ftoy::Video::VideoDecoder decoder(source);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    Ftoy::Video::VideoFrameInfo info;
    double previous = 0, last = 0, lastDuration = 0, expected = 0;
    while (decoder.next(pixels, info))
    {
        if (info.pts <= 0.11) expected = info.pts;
        previous = last;
        last = info.pts;
        lastDuration = info.duration;
    }
    const auto duration = last + (lastDuration > 0 ? lastDuration : last - previous);
    ASSERT_GT(duration, 0);
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iChannelTime[0], 0, 0, 1); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = stem;
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 2;
    run.delta = duration + 0.11;
    const auto image = Ftoy::App::runAutomated(run);
    ASSERT_GE(image.pixels.size(), 4u);
    EXPECT_NEAR(image.pixels[0], expected * 255, 2);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, VideoSnapshotIsSharedByCubeAndVolumePasses)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-passes";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    auto project = Ftoy::Project::Project {};
    auto video = Ftoy::Project::ProjectChannel {};
    video.source = Ftoy::Project::ChannelSource::Video;
    video.assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    project.cubeA.emplace();
    project.cubeA->channels[0] = video;
    project.cubeA->source = "void mainCubemap(out vec4 c, vec2 p, vec3 o, vec3 d) { c = vec4(iChannelTime[0],0,0,1); }";
    project.volumeA.emplace();
    project.volumeA->channels[0] = video;
    project.volumeA->source = "void mainVolume(out vec4 c, vec3 p) { c = vec4(iChannelTime[0],0,0,1); }";
    project.image.channels[0] = video;
    project.image.channels[1].source = Ftoy::Project::ChannelSource::CubeA;
    project.image.channels[2].source = Ftoy::Project::ChannelSource::VolumeA;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iChannelTime[0], "
        "texture(iChannel1, vec3(1,0,0)).r, texture(iChannel2, vec3(0.5)).r, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 2;
    run.delta = 0.11;
    const auto image = Ftoy::App::runAutomated(run);
    ASSERT_GE(image.pixels.size(), 4u);
    for (std::size_t component = 0; component < 3; ++component)
        EXPECT_NEAR(image.pixels[component], 25.5, 2);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, InvalidVideoReplacementKeepsTheWorkingBinding)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-invalid-video";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    { std::ofstream file(directory / "invalid.webm"); file << "not a video"; }
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iChannelTime[0], 0, 0, 1); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 3;
    run.delta = 0.11;
    run.frameActions.resize(3);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        Ftoy::App::ChannelPatch patch;
        Ftoy::App::ChannelSourceValue source;
        source.type = Ftoy::Project::ChannelSource::Video;
        source.assetPath = "invalid.webm";
        patch.source = source;
        session.updateChannel("image", 0, patch);
    };
    run.frameActions[1].compile = true;
    run.frameActions[1].expectCompileFailure = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 3u);
    ASSERT_GE(frames[2].pixels.size(), 4u);
    EXPECT_NEAR(frames[2].pixels[0], 0.2 * 255, 2);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, InvalidVideoProjectKeepsTheWorkingRenderer)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-invalid-video-project";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    { std::ofstream file(directory / "second/invalid.webm"); file << "not a video"; }
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    Ftoy::Project::saveProject(directory / "first/project.json", project);
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    project.image.channels[0].assetId.clear();
    project.image.channels[0].assetPath = "invalid.webm";
    Ftoy::Project::saveProject(directory / "second/project.json", project);
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 1;
    run.expectReplacementCompileFailure = true;
    run.frames = 3;
    const auto result = Ftoy::App::runAutomated(run);
    ASSERT_GE(result.pixels.size(), 4u);
    EXPECT_EQ(result.pixels[0], 0);
    EXPECT_EQ(result.pixels[1], 255);
    EXPECT_EQ(result.pixels[2], 0);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, SoundSamplesTheCurrentVideoSnapshot)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-sound";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const std::string stem = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0,0,0,1); }";
    project.sound.emplace();
    project.sound->source = "vec2 mainSound(int s, float t) { return vec2(texelFetch(iChannel0, ivec2(64,10), 0).r); }";
    project.sound->channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.sound->channels[0].assetId = stem;
    project.sound->channels[0].flipY = false;
    Ftoy::Project::saveProject(directory / "project.json", project);
    const auto source = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS).parent_path().parent_path() /
        "resources/videos" / (stem + ".webm");
    Ftoy::Video::VideoDecoder decoder(source);
    std::vector<std::uint8_t> pixels(decoder.frameBytes());
    Ftoy::Video::VideoFrameInfo info;
    ASSERT_TRUE(decoder.next(pixels, info));
    const auto expected = pixels[(static_cast<std::size_t>(10) * decoder.width() + 64) * 4] / 255.0;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 50;
    run.delta = 0.0001;
    run.audioFramesPerFrame = 1;
    std::vector<float> samples;
    run.audioSamples = &samples;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_FALSE(samples.empty());
    for (const auto sample : samples) EXPECT_NEAR(sample, expected, 0.001);
    project.sound->source = "vec2 mainSound(int s, float t) { return vec2(iChannelTime[0]); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    samples.clear();
    run.frames = 100;
    run.delta = 0.01;
    run.audioFramesPerFrame = 64;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_FALSE(samples.empty());
    EXPECT_GT(*std::max_element(samples.begin(), samples.end()), 0.1f);
    std::filesystem::remove_all(directory);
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
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-invalid-shader";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const auto fixture = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / "invalid_shader";
    std::filesystem::copy_file(fixture / "project.json", directory / "project.json");
    std::filesystem::copy_file(fixture / "image.glsl", directory / "image.glsl");
    run.projectPath = directory / "project.json";
    EXPECT_THROW(Ftoy::App::runAutomated(run), std::runtime_error);
    run.frames = 0;
    EXPECT_THROW(Ftoy::App::runAutomated(run), std::invalid_argument);
    std::filesystem::remove_all(directory);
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

TEST(AutomatedApplicationTest, RelocatedResources)
{
    if (std::getenv("FRAGMENTOY_PORTABLE_TEST") == nullptr) GTEST_SKIP();
    const auto resources = Ftoy::Platform::getResourcesPath();
    auto manifest = std::ifstream(resources / "assets.json", std::ios::binary);
    const auto contents = std::string(std::istreambuf_iterator<char>(manifest), {});
    ASSERT_NE(contents.find("portable-test-marker"), std::string::npos);
    auto run = configuration();
    run.frameActions.resize(1);
    run.frameActions[0].edit = [](Ftoy::App::ProjectSession& session)
    {
        EXPECT_TRUE(std::ranges::any_of(session.getAssets(), [](const auto& asset)
        {
            return asset.name == "portable-test-marker";
        }));
    };
    checkImage(Ftoy::App::runAutomated(run), 0);
}

TEST(AutomatedApplicationTest, MissingRelocatedResources)
{
    if (std::getenv("FRAGMENTOY_PORTABLE_TEST") == nullptr) GTEST_SKIP();
    const auto path = Ftoy::Platform::getResourcesPath() / "assets.json";
    try
    {
        static_cast<void>(Ftoy::App::runAutomated(configuration()));
        FAIL() << "Missing manifest was accepted";
    }
    catch (const std::exception& error)
    {
        EXPECT_NE(std::string(error.what()).find(Ftoy::Project::pathUtf8(path)), std::string::npos);
    }
}

TEST(AutomatedApplicationTest, AsyncPreparationKeepsPreviousProgramUntilPublication)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-async-shader";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 5;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(5);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
        proceed.release();
    };
    run.frameActions[2].waitForShader = true;
    run.frameActions[3].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "invalid shader";
    };
    run.frameActions[3].requestCompile = true;
    run.frameActions[3].expectCompileFailure = true;
    run.frameActions[4].waitForShader = true;
    run.frameActions[4].expectCompileFailure = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 5u);
    for (const auto index : {0, 1})
    {
        ASSERT_GE(frames[index].pixels.size(), 4u);
        EXPECT_EQ(frames[index].pixels[0], 255);
        EXPECT_EQ(frames[index].pixels[1], 0);
    }
    ASSERT_GE(frames[2].pixels.size(), 4u);
    EXPECT_EQ(frames[2].pixels[0], 0);
    EXPECT_EQ(frames[2].pixels[1], 255);
    for (const auto index : {3, 4})
    {
        ASSERT_GE(frames[index].pixels.size(), 4u);
        EXPECT_EQ(frames[index].pixels[0], 0);
        EXPECT_EQ(frames[index].pixels[1], 255);
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, ProjectReplacementSupersedesInFlightPreparation)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-async-replace";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "first/project.json", project);
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 1, 1); }";
    Ftoy::Project::saveProject(directory / "second/project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 2;
    run.asynchronousShaders = true;
    run.frames = 3;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(3);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
        proceed.release();
    };
    run.frameActions[2].waitForShader = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 3u);
    EXPECT_EQ(frames[1].pixels[0], 255);
    EXPECT_EQ(frames[1].pixels[1], 0);
    EXPECT_EQ(frames[2].pixels[0], 0);
    EXPECT_EQ(frames[2].pixels[1], 0);
    EXPECT_EQ(frames[2].pixels[2], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, EditingWithoutCompilingInvalidatesInFlightResult)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-async-edit";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 4;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(4);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "invalid shader";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
    };
    run.frameActions[2].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 1, 1); }";
    };
    run.frameActions[3].beforeFrame = [&] { proceed.release(); };
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 4u);
    for (const auto& frame : frames)
    {
        ASSERT_GE(frame.pixels.size(), 4u);
        EXPECT_EQ(frame.pixels[0], 255);
        EXPECT_EQ(frame.pixels[1], 0);
        EXPECT_EQ(frame.pixels[2], 0);
    }
    EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, AsyncShaderWaitsForDelayedVideoBeforePublishing)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-video-async-shader";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "first");
    std::filesystem::create_directories(directory / "second");
    auto project = Ftoy::Project::Project {};
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    Ftoy::Project::saveProject(directory / "first/project.json", project);
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iTime, iChannelTime[0], 1, 1); }";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Video;
    project.image.channels[0].assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    Ftoy::Project::saveProject(directory / "second/project.json", project);

    auto proceed = std::binary_semaphore {0};
    auto run = configuration();
    run.projectPath = directory / "first/project.json";
    run.replacementProjectPath = directory / "second/project.json";
    run.replaceProjectAtFrame = 1;
    run.frames = 4;
    run.delta = 1;
    run.asynchronousVideo = true;
    run.asynchronousShaders = true;
    run.videoInitializing = [&] { proceed.acquire(); };
    run.frameActions.resize(4);
    run.frameActions[1].togglePause = true;
    run.frameActions[2].beforeFrame = [&] { proceed.release(); };
    run.frameActions[2].waitForVideo = true;
    run.frameActions[2].waitForShader = true;
    auto frames = std::vector<Ftoy::Render::CapturedImage> {};
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(frames.size(), 4u);
    EXPECT_EQ(frames[1].pixels[1], 255);
    for (std::size_t i = 2; i < frames.size(); ++i)
    {
        ASSERT_GE(frames[i].pixels.size(), 4u);
        EXPECT_EQ(frames[i].pixels[0], 0) << i;
        EXPECT_EQ(frames[i].pixels[1], 0) << i;
        EXPECT_EQ(frames[i].pixels[2], 255) << i;
    }
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, McpCompilationCompletesAfterWorkerResult)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-mcp-compile";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto complete = false;
    Ftoy::Mcp::DispatchResult response;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 3;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(3);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[1].mcpCompile = [&](Ftoy::Mcp::DispatchResult result)
    {
        response = std::move(result);
        complete = true;
    };
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
        EXPECT_FALSE(complete);
        proceed.release();
    };
    run.frameActions[2].waitForShader = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_TRUE(complete);
    EXPECT_TRUE(response.success);
    EXPECT_TRUE(response.value.empty());
    EXPECT_EQ(frames[1].pixels[0], 255);
    EXPECT_EQ(frames[2].pixels[1], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, McpCompilationReportsShaderFailure)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-mcp-failure";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto complete = false;
    Ftoy::Mcp::DispatchResult response;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 3;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(3);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { invalid; }";
    };
    run.frameActions[1].mcpCompile = [&](Ftoy::Mcp::DispatchResult result)
    {
        response = std::move(result);
        complete = true;
    };
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
        proceed.release();
    };
    run.frameActions[2].waitForShader = true;
    run.frameActions[2].expectCompileFailure = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_TRUE(complete);
    EXPECT_FALSE(response.success);
    EXPECT_FALSE(response.value.empty());
    EXPECT_FALSE(response.diagnostics.empty());
    EXPECT_EQ(frames[2].pixels[0], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, NewMcpCompileSupersedesPreviousRequest)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-mcp-supersede";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto firstDone = false;
    auto secondDone = false;
    Ftoy::Mcp::DispatchResult first, second;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.settingsPath = directory / "settings.json";
    Ftoy::App::ApplicationSettingsStorage storage(*run.settingsPath);
    auto settings = storage.getSettings();
    settings.alwaysSaveIntermediates = true;
    storage.save(settings);
    run.frames = 4;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(4);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[1].mcpCompile = [&](Ftoy::Mcp::DispatchResult result)
    {
        first = std::move(result);
        firstDone = true;
    };
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
    };
    run.frameActions[2].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 0, 1, 1); }";
    };
    run.frameActions[2].mcpCompile = [&](Ftoy::Mcp::DispatchResult result)
    {
        second = std::move(result);
        secondDone = true;
    };
    run.frameActions[3].beforeFrame = [&] { proceed.release(); };
    run.frameActions[3].waitForShader = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_TRUE(firstDone);
    EXPECT_EQ(first.error, "Compilation superseded");
    EXPECT_TRUE(secondDone);
    EXPECT_TRUE(second.success);
    EXPECT_TRUE(second.value.empty());
    EXPECT_EQ(frames[2].pixels[0], 255);
    EXPECT_EQ(frames[3].pixels[2], 255);
    auto dumpCount = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory / "output"))
    {
        EXPECT_TRUE(entry.path().filename().string().starts_with("success-"));
        ++dumpCount;
    }
    EXPECT_EQ(dumpCount, 2);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, SupersededCompileAndPlaybackPreserveLastCompilationOutput)
{
    const auto directory = std::filesystem::temp_directory_path() / ("fragmentoy-output-superseded-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.asynchronousShaders = true;
    run.frames = 6;
    run.frameActions.resize(6);
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 3)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    auto output = std::vector<Ftoy::App::CompilationOutput> {};
    for (auto& action : run.frameActions)
        action.observeCompilationOutput = [&](const auto& value) { output.emplace_back(value); };
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "invalid shader";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].waitForShader = true;
    run.frameActions[2].expectCompileFailure = true;
    run.frameActions[3].edit = [project](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = project.image.source;
    };
    run.frameActions[3].requestCompile = true;
    run.frameActions[4].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
    };
    run.frameActions[4].cancelPendingCompile = true;
    run.frameActions[4].togglePause = true;
    run.frameActions[5].beforeFrame = [&] { proceed.release(); };
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(output.size(), 6u);
    EXPECT_FALSE(output[0].open);
    EXPECT_TRUE(output[2].open);
    EXPECT_TRUE(output[2].text.starts_with("Compilation failed"));
    EXPECT_EQ(output[3].text, output[2].text);
    EXPECT_EQ(output[4].text, output[2].text);
    EXPECT_EQ(output[5].text, output[2].text);
    EXPECT_TRUE(output[5].open);
    std::filesystem::remove_all(directory);
}

static GLsync GLAPIENTRY failSoundFence(GLenum, GLbitfield)
{
    return nullptr;
}

TEST(AutomatedApplicationTest, SoundPlaybackDiagnosticDoesNotEraseCompilationOutput)
{
    const auto directory = std::filesystem::temp_directory_path() / ("fragmentoy-output-sound-error-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    struct FenceGuard
    {
        PFNGLFENCESYNCPROC original = nullptr;
        void install()
        {
            original = __glewFenceSync;
            __glewFenceSync = failSoundFence;
        }
        ~FenceGuard()
        {
            if (original != nullptr)
                __glewFenceSync = original;
        }
    } fence;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frameActions.resize(1);
    run.frameActions[0].beforeFrame = [&] { fence.install(); };
    auto output = Ftoy::App::CompilationOutput {};
    auto observed = false;
    run.frameActions[0].observeCompilationOutput = [&](const auto& value)
    {
        output = value;
        observed = true;
    };
    try
    {
        static_cast<void>(Ftoy::App::runAutomated(run));
        FAIL() << "Expected the forced Sound submission error";
    }
    catch (const std::runtime_error& error)
    {
        EXPECT_NE(std::string(error.what()).find("Sound readback submission failed"), std::string::npos);
    }
    EXPECT_TRUE(observed);
    EXPECT_FALSE(output.open);
    EXPECT_TRUE(output.text.starts_with("Compilation succeeded"));
    EXPECT_EQ(output.text.find("Sound readback submission failed"), std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, StartupSpirvOverrideAndUnsupportedCapability)
{
    auto run = configuration();
    auto observedSpirv = true;
    run.spirvPreference = true;
    run.spirvOverride = true;
    run.forceSpirvUnsupported = true;
    run.prepareShader = [&](const auto& input)
    {
        observedSpirv = input.spirv;
        return Ftoy::Render::prepareShader(input);
    };
    EXPECT_NO_THROW(static_cast<void>(Ftoy::App::runAutomated(run)));
    EXPECT_FALSE(observedSpirv);
    run.forceSpirvUnsupported = false;
    run.spirvOverride = false;
    observedSpirv = true;
    EXPECT_NO_THROW(static_cast<void>(Ftoy::App::runAutomated(run)));
    EXPECT_FALSE(observedSpirv);
    auto supported = false;
    run.spirvOverride = true;
    run.reportSpirvCapability = [&](const bool available) { supported = available; };
    EXPECT_NO_THROW(static_cast<void>(Ftoy::App::runAutomated(run)));
    EXPECT_EQ(observedSpirv, supported);
}

TEST(AutomatedApplicationTest, SpirvModeChangeSupersedesInFlightCompilation)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-spirv-switch";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto supported = false;
    auto calls = 0;
    auto observedSpirv = false;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 4;
    run.asynchronousShaders = true;
    run.reportSpirvCapability = [&](const bool available) { supported = available; };
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2 && supported)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        if (input.spirv)
            observedSpirv = true;
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(4);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].beforeFrame = [&]
    {
        if (supported && !entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
    };
    run.frameActions[2].setSpirv = true;
    run.frameActions[3].beforeFrame = [&] { if (supported) proceed.release(); };
    run.frameActions[3].waitForShader = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    if (!supported)
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    EXPECT_TRUE(observedSpirv);
    ASSERT_EQ(frames.size(), 4u);
    EXPECT_EQ(frames[2].pixels[0], 255);
    EXPECT_EQ(frames[2].pixels[1], 0);
    EXPECT_EQ(frames[3].pixels[0], 0);
    EXPECT_EQ(frames[3].pixels[1], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, SpirvLaunchOverrideDoesNotOverwriteSavedPreference)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-spirv-preference";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const auto settingsPath = directory / "settings.json";
    Ftoy::App::ApplicationSettingsStorage storage(settingsPath);
    auto settings = storage.getSettings();
    settings.spirvEnabled = true;
    storage.save(settings);
    const auto initialWriteTime = std::filesystem::last_write_time(settingsPath);
    auto run = configuration();
    run.settingsPath = settingsPath;
    run.spirvOverride = false;
    EXPECT_NO_THROW(static_cast<void>(Ftoy::App::runAutomated(run)));
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(settingsPath).getSettings().spirvEnabled);
    EXPECT_EQ(std::filesystem::last_write_time(settingsPath), initialWriteTime);
    run.spirvOverride = true;
    run.forceSpirvUnsupported = true;
    EXPECT_NO_THROW(static_cast<void>(Ftoy::App::runAutomated(run)));
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(settingsPath).getSettings().spirvEnabled);
    EXPECT_EQ(std::filesystem::last_write_time(settingsPath), initialWriteTime);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, SpirvModeActionPersistsPreferenceWithoutDirtyingProject)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-spirv-persist";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0.25, 0.5, 0.75, 1); }";
    const auto projectPath = directory / "project.json";
    const auto settingsPath = directory / "settings.json";
    Ftoy::Project::saveProject(projectPath, project);
    const auto projectWriteTime = std::filesystem::last_write_time(projectPath);
    auto supported = false;
    auto run = configuration();
    run.projectPath = projectPath;
    run.settingsPath = settingsPath;
    run.frames = 3;
    run.asynchronousShaders = true;
    run.reportSpirvCapability = [&](const bool available) { supported = available; };
    run.frameActions.resize(3);
    run.frameActions[1].setSpirv = true;
    run.frameActions[2].waitForShader = true;
    run.frameActions[2].edit = [](Ftoy::App::ProjectSession& session) { EXPECT_FALSE(session.isDirty()); };
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    if (!supported)
    {
        std::filesystem::remove_all(directory);
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    }
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(settingsPath).getSettings().spirvEnabled);
    EXPECT_EQ(std::filesystem::last_write_time(projectPath), projectWriteTime);
    ASSERT_EQ(frames.size(), 3u);
    EXPECT_EQ(frames[0].pixels, frames[2].pixels);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, ManualCompilesAreIgnoredWhileNewerInternalCompileCompletes)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-progress";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    std::vector<bool> accepted;
    std::vector<Ftoy::App::CompilationState> states;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 5;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(5);
    for (auto& action : run.frameActions)
        action.observeCompilationState = [&](const auto state) { states.emplace_back(state); };
    for (const auto index : {1, 2, 3})
    {
        run.frameActions[index].manualCompile = true;
        run.frameActions[index].manualCompileResult = [&](const bool value) { accepted.push_back(value); };
    }
    run.frameActions[3].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
    };
    run.frameActions[3].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    };
    run.frameActions[3].requestCompile = true;
    run.frameActions[4].beforeFrame = [&] { proceed.release(); };
    run.frameActions[4].waitForShader = true;
    std::vector<Ftoy::Render::CapturedImage> frames;
    run.frameImages = &frames;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(accepted.size(), 3u);
    EXPECT_TRUE(accepted[0]);
    EXPECT_FALSE(accepted[1]);
    EXPECT_FALSE(accepted[2]);
    ASSERT_EQ(states.size(), 5u);
    EXPECT_EQ(states[0], Ftoy::App::CompilationState::Succeeded);
    EXPECT_EQ(states[1], Ftoy::App::CompilationState::Pending);
    EXPECT_EQ(states[2], Ftoy::App::CompilationState::Running);
    EXPECT_EQ(states[3], Ftoy::App::CompilationState::Running);
    EXPECT_EQ(states[4], Ftoy::App::CompilationState::Succeeded);
    EXPECT_EQ(calls, 3);
    EXPECT_EQ(frames[3].pixels[0], 255);
    EXPECT_EQ(frames[4].pixels[1], 255);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, CancellingPendingVideoCompilationEndsBusyState)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-progress-video";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore proceed(0);
    std::vector<Ftoy::App::CompilationState> states;
    auto accepted = true;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 4;
    run.asynchronousShaders = true;
    run.asynchronousVideo = true;
    run.videoInitializing = [&] { (void)proceed.try_acquire_for(std::chrono::seconds(10)); };
    run.frameActions.resize(4);
    for (auto& action : run.frameActions)
        action.observeCompilationState = [&](const auto state) { states.emplace_back(state); };
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        auto patch = Ftoy::App::ChannelPatch {};
        auto source = Ftoy::App::ChannelSourceValue {};
        source.type = Ftoy::Project::ChannelSource::Video;
        source.assetId = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
        patch.source = source;
        session.updateChannel("image", 0, patch);
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].manualCompile = true;
    run.frameActions[2].manualCompileResult = [&](const bool value) { accepted = value; };
    run.frameActions[2].cancelPendingCompile = true;
    run.frameActions[3].beforeFrame = [&] { proceed.release(); };
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(states.size(), 4u);
    EXPECT_EQ(states[1], Ftoy::App::CompilationState::Pending);
    EXPECT_FALSE(accepted);
    EXPECT_EQ(states[2], Ftoy::App::CompilationState::Superseded);
    EXPECT_EQ(states[3], Ftoy::App::CompilationState::Superseded);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, FailedCompileClearsBusyAndAllowsManualRetry)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-progress-failure";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    std::binary_semaphore entered(0);
    std::binary_semaphore proceed(0);
    auto calls = 0;
    auto accepted = false;
    std::vector<Ftoy::App::CompilationState> states;
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 4;
    run.asynchronousShaders = true;
    run.prepareShader = [&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.release();
            if (!proceed.try_acquire_for(std::chrono::seconds(10)))
                throw std::runtime_error("Shader preparation gate timed out");
        }
        return Ftoy::Render::prepareShader(input);
    };
    run.frameActions.resize(4);
    for (auto& action : run.frameActions)
        action.observeCompilationState = [&](const auto state) { states.emplace_back(state); };
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "invalid shader";
    };
    run.frameActions[1].requestCompile = true;
    run.frameActions[2].beforeFrame = [&]
    {
        if (!entered.try_acquire_for(std::chrono::seconds(5)))
            throw std::runtime_error("Shader worker did not start");
        proceed.release();
    };
    run.frameActions[2].waitForShader = true;
    run.frameActions[2].expectCompileFailure = true;
    run.frameActions[3].manualCompile = true;
    run.frameActions[3].manualCompileResult = [&](const bool value) { accepted = value; };
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_EQ(states.size(), 4u);
    EXPECT_EQ(states[1], Ftoy::App::CompilationState::Running);
    EXPECT_EQ(states[2], Ftoy::App::CompilationState::Failed);
    EXPECT_EQ(states[3], Ftoy::App::CompilationState::Pending);
    EXPECT_TRUE(accepted);
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, ShaderFailureWritesDumpOnlyAfterFailure)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-shader-dump";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1.0); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    run.frames = 2;
    run.frameActions.resize(2);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "invalid shader";
    };
    run.frameActions[1].compile = true;
    run.frameActions[1].expectCompileFailure = true;
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_TRUE(std::filesystem::is_directory(directory / "output"));
    const auto failure = std::filesystem::directory_iterator(directory / "output")->path();
    EXPECT_TRUE(std::filesystem::is_regular_file(failure / "diagnostics.txt"));
    EXPECT_TRUE(std::filesystem::is_regular_file(failure / "Vertex.glsl"));
    EXPECT_FALSE(std::filesystem::exists(failure / "Image.glsl"));
    EXPECT_FALSE(std::filesystem::exists(failure / "Image.internal.bin"));
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, AlwaysSaveIntermediatesWritesSuccessfulCompiles)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-success-dump";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1.0); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.settingsPath = directory / "settings.json";
    Ftoy::App::ApplicationSettingsStorage storage(*run.settingsPath);
    auto settings = storage.getSettings();
    settings.alwaysSaveIntermediates = true;
    storage.save(settings);
    for (const bool asynchronous : {false, true})
    {
        run.asynchronousShaders = asynchronous;
        static_cast<void>(Ftoy::App::runAutomated(run));
    }
    ASSERT_TRUE(std::filesystem::is_directory(directory / "output"));
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory / "output"))
    {
        EXPECT_TRUE(entry.path().filename().string().starts_with("success-"));
        EXPECT_TRUE(std::filesystem::is_regular_file(entry.path() / "diagnostics.txt"));
        EXPECT_TRUE(std::filesystem::is_regular_file(entry.path() / "Vertex.glsl"));
        EXPECT_TRUE(std::filesystem::is_regular_file(entry.path() / "Image.angle.glsl"));
        EXPECT_TRUE(std::filesystem::is_regular_file(entry.path() / "Image.glsl"));
        const auto binary = entry.path() / "Image.internal.bin";
        const auto format = entry.path() / "Image.internal.format.txt";
        EXPECT_EQ(std::filesystem::exists(binary), std::filesystem::exists(format));
        if (std::filesystem::exists(binary))
        {
            EXPECT_GT(std::filesystem::file_size(binary), 0u);
            EXPECT_GT(std::filesystem::file_size(format), 0u);
        }
        EXPECT_FALSE(std::filesystem::exists(entry.path() / "Vertex.internal.bin"));
        ++count;
    }
    EXPECT_EQ(count, 2u);
    settings.alwaysSaveIntermediates = false;
    storage.save(settings);
    std::filesystem::remove_all(directory / "output");
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, ShaderFailureDumpPolicyIsIndependentOfPreferenceAndExecutionMode)
{
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-automated-dump-policy-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    for (const auto asynchronous : {false, true})
    {
        for (const auto alwaysSave : {false, true})
        {
            SCOPED_TRACE(::testing::Message() << "async=" << asynchronous << ", alwaysSave=" << alwaysSave);
            const auto directory = root / (std::to_string(asynchronous) + std::to_string(alwaysSave));
            std::filesystem::create_directories(directory);
            Ftoy::Project::Project project;
            project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
            Ftoy::Project::saveProject(directory / "project.json", project);
            const auto settingsPath = directory / "settings.json";
            Ftoy::App::ApplicationSettingsStorage storage(settingsPath);
            auto settings = storage.getSettings();
            settings.alwaysSaveIntermediates = alwaysSave;
            storage.save(settings);
            auto run = configuration();
            run.projectPath = directory / "project.json";
            run.settingsPath = settingsPath;
            run.asynchronousShaders = asynchronous;
            run.frames = asynchronous ? 3 : 2;
            run.frameActions.resize(static_cast<std::size_t>(run.frames));
            run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
            {
                session.getProject().image.source = "invalid shader";
            };
            if (asynchronous)
            {
                run.frameActions[1].requestCompile = true;
                run.frameActions[2].waitForShader = true;
                run.frameActions[2].expectCompileFailure = true;
            }
            else
            {
                run.frameActions[1].compile = true;
                run.frameActions[1].expectCompileFailure = true;
            }
            static_cast<void>(Ftoy::App::runAutomated(run));
            auto successes = 0;
            auto failures = 0;
            for (const auto& entry : std::filesystem::directory_iterator(directory / "output"))
            {
                const auto name = entry.path().filename().string();
                successes += name.starts_with("success-") ? 1 : 0;
                failures += name.starts_with("failure-") ? 1 : 0;
                EXPECT_TRUE(std::filesystem::is_regular_file(entry.path() / "diagnostics.txt"));
            }
            EXPECT_EQ(successes, alwaysSave ? 1 : 0);
            EXPECT_EQ(failures, 1);
        }
    }
    std::filesystem::remove_all(root);
}

TEST(AutomatedApplicationTest, ChangingDumpPreferenceDoesNotRecompileOrDirtyProject)
{
    const auto directory = std::filesystem::temp_directory_path() / ("fragmentoy-automated-dump-toggle-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.settingsPath = directory / "settings.json";
    run.frames = 3;
    run.frameActions.resize(3);
    run.frameActions[1].setAlwaysSaveIntermediates = true;
    run.frameActions[2].setAlwaysSaveIntermediates = false;
    std::atomic<int> preparations {0};
    run.prepareShader = [&](const auto& input)
    {
        ++preparations;
        return Ftoy::Render::prepareShader(input);
    };
    auto dirtyStates = std::vector<bool> {};
    for (auto& action : run.frameActions)
        action.observeProjectDirty = [&](const bool dirty) { dirtyStates.emplace_back(dirty); };
    static_cast<void>(Ftoy::App::runAutomated(run));
    EXPECT_EQ(preparations.load(), 1);
    EXPECT_EQ(dirtyStates, (std::vector<bool>{false, false, false}));
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(*run.settingsPath).getSettings().alwaysSaveIntermediates);
    EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    std::filesystem::remove_all(directory);
}

TEST(AutomatedApplicationTest, NonShaderPreparationFailureDoesNotWriteFailureDump)
{
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-automated-nonshader-dump-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    for (const auto asynchronous : {false, true})
    {
        SCOPED_TRACE(asynchronous);
        const auto directory = root / std::to_string(asynchronous);
        std::filesystem::create_directories(directory);
        Ftoy::Project::Project project;
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        Ftoy::Project::saveProject(directory / "project.json", project);
        auto run = configuration();
        run.projectPath = directory / "project.json";
        run.asynchronousShaders = asynchronous;
        run.frames = 2;
        run.frameActions.resize(2);
        run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
        {
            auto& channel = session.getProject().image.channels[0];
            channel.source = Ftoy::Project::ChannelSource::Texture2D;
            channel.assetPath = "missing-image.png";
        };
        run.frameActions[1].compile = true;
        run.frameActions[1].expectCompileFailure = true;
        static_cast<void>(Ftoy::App::runAutomated(run));
        EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    }
    std::filesystem::remove_all(root);
}

TEST(AutomatedApplicationTest, UnsavedProjectCompilesDoNotWriteDumps)
{
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-automated-unsaved-dump-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    for (auto scenario = 0; scenario < 4; ++scenario)
    {
        const auto alwaysSave = (scenario & 1) != 0;
        const auto asynchronous = (scenario & 2) != 0;
        SCOPED_TRACE(scenario);
        const auto directory = root / std::to_string(scenario);
        std::filesystem::create_directories(directory);
        Ftoy::Project::Project project;
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        Ftoy::Project::saveProject(directory / "project.json", project);
        const auto settingsPath = directory / "settings.json";
        Ftoy::App::ApplicationSettingsStorage storage(settingsPath);
        auto settings = storage.getSettings();
        settings.alwaysSaveIntermediates = alwaysSave;
        storage.save(settings);
        auto run = configuration();
        run.projectPath = directory / "project.json";
        run.settingsPath = settingsPath;
        run.asynchronousShaders = asynchronous;
        run.frames = asynchronous ? 4 : 3;
        run.frameActions.resize(static_cast<std::size_t>(run.frames));
        run.frameActions[1].edit = [project](Ftoy::App::ProjectSession& session)
        {
            session.replaceImported(project);
        };
        run.frameActions[1].compile = true;
        run.frameActions[2].edit = [](Ftoy::App::ProjectSession& session)
        {
            session.getProject().image.source = "invalid shader";
        };
        run.frameActions[2].waitForShader = asynchronous;
        run.frameActions[2].compile = true;
        run.frameActions[asynchronous ? 3 : 2].waitForShader = asynchronous;
        run.frameActions[asynchronous ? 3 : 2].expectCompileFailure = true;
        static_cast<void>(Ftoy::App::runAutomated(run));
        if (alwaysSave)
        {
            ASSERT_TRUE(std::filesystem::is_directory(directory / "output"));
            EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory / "output"),
                std::filesystem::directory_iterator()), 1);
        }
        else
            EXPECT_FALSE(std::filesystem::exists(directory / "output"));
    }
    std::filesystem::remove_all(root);
}

TEST(AutomatedApplicationTest, DriverCompilationFailureWritesPreparedSource)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-driver-dump";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1.0); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 2;
    run.frameActions.resize(2);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0.5); }";
    };
    run.frameActions[1].compile = true;
    run.frameActions[1].expectCompileFailure = true;
    run.prepareShader = [](const Ftoy::Render::ShaderPreparationInput& input)
    {
        auto result = Ftoy::Render::prepareShader(input);
        if (input.source.find("0.5") != std::string::npos)
            result.source = "invalid driver shader";
        return result;
    };
    static_cast<void>(Ftoy::App::runAutomated(run));
    ASSERT_TRUE(std::filesystem::is_directory(directory / "output"));
    const auto failure = std::filesystem::directory_iterator(directory / "output")->path();
    std::ifstream source(failure / "Image.glsl");
    const std::string contents((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    EXPECT_EQ(contents, "invalid driver shader");
    EXPECT_TRUE(std::filesystem::exists(failure / "Image.angle.glsl"));
    EXPECT_FALSE(std::filesystem::exists(failure / "Image.internal.bin"));
    std::filesystem::remove_all(directory);
}

namespace
{
PFNGLGETPROGRAMIVPROC originalGetProgramiv = nullptr;

void GLAPIENTRY failNextLinkStatus(const GLuint program, const GLenum parameter, GLint* value)
{
    originalGetProgramiv(program, parameter, value);
    if (parameter == GL_LINK_STATUS)
    {
        *value = GL_FALSE;
        __glewGetProgramiv = originalGetProgramiv;
    }
}
}

TEST(AutomatedApplicationTest, ProgramLinkFailureWritesDump)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-automated-link-dump";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    Ftoy::Project::Project project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1.0); }";
    Ftoy::Project::saveProject(directory / "project.json", project);
    auto run = configuration();
    run.projectPath = directory / "project.json";
    run.frames = 2;
    run.frameActions.resize(2);
    run.frameActions[1].edit = [](Ftoy::App::ProjectSession& session)
    {
        session.getProject().image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0.5); }";
        originalGetProgramiv = __glewGetProgramiv;
        __glewGetProgramiv = failNextLinkStatus;
    };
    run.frameActions[1].compile = true;
    run.frameActions[1].expectCompileFailure = true;
    try
    {
        static_cast<void>(Ftoy::App::runAutomated(run));
    }
    catch (...)
    {
        if (originalGetProgramiv != nullptr) __glewGetProgramiv = originalGetProgramiv;
        throw;
    }
    ASSERT_TRUE(std::filesystem::is_directory(directory / "output"));
    const auto failure = std::filesystem::directory_iterator(directory / "output")->path();
    EXPECT_TRUE(std::filesystem::exists(failure / "diagnostics.txt"));
    EXPECT_TRUE(std::filesystem::exists(failure / "Vertex.glsl"));
    EXPECT_TRUE(std::filesystem::exists(failure / "Image.glsl"));
    EXPECT_FALSE(std::filesystem::exists(failure / "Image.internal.bin"));
    std::filesystem::remove_all(directory);
}
