#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <iostream>
#include <limits>
#include <ranges>
#include <string>
#include <thread>
#include <vector>

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include "App/SoundPlayback.hpp"
#include "Assets/ChannelAssets.hpp"
#include "Platform/ChannelThumbnails.hpp"
#include "Platform/FramebufferCapture.hpp"
#include "Render/ImageRenderer.hpp"
#include "Render/UniformLocations.hpp"
#include "Video/VideoConfig.hpp"


using Ftoy::Render::ImageChannel;
using Ftoy::Render::ImageFrame;
using Ftoy::Render::ImageProject;
using Ftoy::Render::ImageRenderer;


class ImageRendererTest : public ::testing::Test
{
protected:
    GLFWwindow* window = nullptr;
    void SetUp() override
    {
#ifdef __linux__
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
#endif
        ASSERT_TRUE(glfwInit());
#ifdef __linux__
        glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
#endif
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        window = glfwCreateWindow(16, 16, "test", nullptr, nullptr);
        ASSERT_NE(window, nullptr);
        glfwMakeContextCurrent(window);
        glewExperimental = GL_TRUE;
        const auto glewStatus = glewInit();
#ifdef __linux__
        ASSERT_TRUE(glewStatus == GLEW_OK || glewStatus == GLEW_ERROR_NO_GLX_DISPLAY);
#else
        ASSERT_EQ(glewStatus, GLEW_OK);
#endif
        ASSERT_TRUE(GLEW_VERSION_4_3);
    }
    void TearDown() override
    {
        if (window)
            glfwDestroyWindow(window);
        glfwTerminate();
    }
    std::array<unsigned char, 4> pixel(ImageRenderer& renderer)
    {
        renderer.render(1, 1, {});
        std::array<unsigned char, 4> result{};
        glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    }
    std::array<float, 4> texturePixel(unsigned texture, int width = 1, int height = 1)
    {
        std::vector<float> pixels(static_cast<std::size_t>(width) * height * 4);
        glBindTexture(GL_TEXTURE_2D, texture);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, pixels.data());
        return {pixels[0], pixels[1], pixels[2], pixels[3]};
    }
};

TEST_F(ImageRendererTest, VideoThumbnailsUsePackagedFirstFrameAndKeepDimensions)
{
    const auto assets = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    Ftoy::Platform::ChannelThumbnails thumbnails;
    auto count = std::size_t {0};
    for (const auto& asset : assets)
    {
        if (!asset.isVideo) continue;
        SCOPED_TRACE(asset.path.string());
        const auto dimensions = thumbnails.add(asset);
        ASSERT_EQ(dimensions, asset.dimensions);
        const auto texture = thumbnails.getTexture(count++);
        ASSERT_NE(texture, 0u);
        auto preview = asset;
        preview.isVideo = false;
        preview.path = asset.previewPath;
        const auto decoded = Ftoy::Assets::decodeChannel(preview, false);
        GLint width = 0, height = 0;
        glBindTexture(GL_TEXTURE_2D, texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
        ASSERT_EQ(width, std::min(decoded.width, 128));
        ASSERT_EQ(height, std::min(decoded.height, 128));
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        EXPECT_TRUE(std::equal(pixels.begin(), pixels.begin() + 4, decoded.pixels[0].begin()));
    }
    EXPECT_EQ(count, 4u);
    Ftoy::Assets::ChannelAsset relative;
    relative.isVideo = true;
    EXPECT_FALSE(thumbnails.add(relative));
    EXPECT_EQ(thumbnails.getTexture(count), 0u);
}

struct VideoTextureCalls
{
    PFNGLTEXTUREVIEWPROC textureView = __glewTextureView;
    PFNGLTEXSTORAGE3DPROC storage = __glewTexStorage3D;
    std::array<GLuint, 2 * Ftoy::Video::videoQueueCapacity> views {};
    std::array<GLuint, 2 * Ftoy::Video::videoQueueCapacity> arrays {};
    std::size_t viewCount = 0;
    std::size_t storageCount = 0;
    ~VideoTextureCalls();
};

static VideoTextureCalls* videoTextureCalls = nullptr;

static void GLAPIENTRY recordVideoTextureView(const GLuint texture, const GLenum target, const GLuint original,
    const GLenum format, const GLuint minLevel, const GLuint levels, const GLuint minLayer, const GLuint layers)
{
    assert(videoTextureCalls != nullptr);
    auto& calls = *videoTextureCalls;
    if (calls.viewCount < calls.views.size())
    {
        calls.views[calls.viewCount] = texture;
        calls.arrays[calls.viewCount] = original;
    }
    ++calls.viewCount;
    calls.textureView(texture, target, original, format, minLevel, levels, minLayer, layers);
}

static void GLAPIENTRY recordVideoStorage(const GLenum target, const GLsizei levels, const GLenum format,
    const GLsizei width, const GLsizei height, const GLsizei depth)
{
    assert(videoTextureCalls != nullptr);
    auto& calls = *videoTextureCalls;
    ++calls.storageCount;
    calls.storage(target, levels, format, width, height, depth);
}

VideoTextureCalls::~VideoTextureCalls()
{
    __glewTextureView = textureView;
    __glewTexStorage3D = storage;
    videoTextureCalls = nullptr;
}

TEST_F(ImageRendererTest, VideoStorageAliasesLayersWithoutSteadyStateAllocation)
{
    VideoTextureCalls calls;
    videoTextureCalls = &calls;
    __glewTextureView = recordVideoTextureView;
    __glewTexStorage3D = recordVideoStorage;
    const std::array<std::uint8_t, 16> first {
        1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255, 10, 11, 12, 255
    };
    const std::array<std::uint8_t, 16> next {
        20, 21, 22, 255, 23, 24, 25, 255, 26, 27, 28, 255, 29, 30, 31, 255
    };
    ImageProject project;
    auto& channel = project.image.channels[0];
    channel.videoId = 17;
    channel.width = channel.height = 2;
    channel.videoFirstFrame = first;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5)); }";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_EQ(calls.storageCount, 2u);
    ASSERT_EQ(calls.viewCount, 2 * Ftoy::Video::videoQueueCapacity);
    ASSERT_NE(calls.arrays[0], 0u);
    EXPECT_NE(calls.arrays[0], calls.arrays[Ftoy::Video::videoQueueCapacity]);
    for (const auto index : {std::size_t {0}, Ftoy::Video::videoQueueCapacity})
    {
        glBindTexture(GL_TEXTURE_2D_ARRAY, calls.arrays[index]);
        GLint immutable = 0, depth = 0;
        glGetTexParameteriv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_DEPTH, &depth);
        EXPECT_EQ(immutable, GL_TRUE);
        EXPECT_EQ(depth, static_cast<GLint>(Ftoy::Video::videoQueueCapacity));
    }
    ASSERT_TRUE(renderer.uploadVideoFrame(17, next, 0.25, error)) << error;
    std::array<std::uint8_t, 2 * 2 * 4 * Ftoy::Video::videoQueueCapacity> arrayPixels {};
    std::array<std::uint8_t, 16> viewPixels {};
    glBindTexture(GL_TEXTURE_2D_ARRAY, calls.arrays[0]);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA, GL_UNSIGNED_BYTE, arrayPixels.data());
    glBindTexture(GL_TEXTURE_2D, calls.views[1]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, viewPixels.data());
    EXPECT_EQ(viewPixels, next);
    EXPECT_TRUE(std::equal(next.begin(), next.end(), arrayPixels.begin() + next.size()));
    const auto storageCount = calls.storageCount;
    const auto viewCount = calls.viewCount;
    for (std::size_t i = 0; i < 3 * Ftoy::Video::videoQueueCapacity; ++i)
    {
        ASSERT_TRUE(renderer.uploadVideoFrame(17, next, 0.25, error)) << error;
        ASSERT_TRUE(renderer.render(1, 1, {}));
    }
    EXPECT_EQ(calls.storageCount, storageCount);
    EXPECT_EQ(calls.viewCount, viewCount);
    for (const auto view : calls.views) EXPECT_TRUE(glIsTexture(view));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, VideoViewsRotatePreserveStateAndRemainTransactional)
{
    const std::array<std::uint8_t, 16> first {
        255, 0, 0, 255, 255, 0, 0, 255,
        0, 0, 255, 255, 0, 0, 255, 255
    };
    const std::array<std::uint8_t, 16> second {
        0, 255, 0, 255, 0, 255, 0, 255,
        255, 255, 0, 255, 255, 255, 0, 255
    };
    ImageProject project;
    auto& channel = project.image.channels[0];
    channel.videoId = 42;
    channel.videoFlipY = true;
    channel.width = channel.height = 2;
    channel.filter = ImageChannel::Filter::Nearest;
    channel.videoFirstFrame = first;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = vec4(texture(iChannel0, vec2(0.25, 0.75)).rgb, iChannelTime[0]);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_TRUE(renderer.hasVideo(42));
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 0}));
    GLint firstView = 0, immutable = 0, firstLayer = -1;
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &firstView);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_VIEW_MIN_LAYER, &firstLayer);
    EXPECT_EQ(immutable, GL_TRUE);

    GLuint unpack = 0;
    glGenBuffers(1, &unpack);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 7);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 2);
    ASSERT_TRUE(renderer.uploadVideoFrame(42, second, 0.5, error)) << error;
    for (const auto [parameter, expected] : std::array<std::pair<GLenum, GLint>, 5> {{
        {GL_PIXEL_UNPACK_BUFFER_BINDING, static_cast<GLint>(unpack)}, {GL_UNPACK_ALIGNMENT, 8},
        {GL_UNPACK_ROW_LENGTH, 7}, {GL_UNPACK_SKIP_ROWS, 1}, {GL_UNPACK_SKIP_PIXELS, 2}}})
    {
        GLint value = 0;
        glGetIntegerv(parameter, &value);
        EXPECT_EQ(value, expected);
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glDeleteBuffers(1, &unpack);
    const auto checkSecond = [&]
    {
        const auto sampled = pixel(renderer);
        EXPECT_EQ(sampled[0], 0);
        EXPECT_EQ(sampled[1], 255);
        EXPECT_EQ(sampled[2], 0);
        EXPECT_NEAR(sampled[3], 128, 1);
    };
    checkSecond();
    GLint nextView = 0, nextLayer = -1;
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &nextView);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_VIEW_MIN_LAYER, &nextLayer);
    EXPECT_NE(firstView, nextView);
    EXPECT_EQ(nextLayer, (firstLayer + 1) % static_cast<GLint>(Ftoy::Video::videoQueueCapacity));
    for (std::size_t i = 1; i < Ftoy::Video::videoQueueCapacity; ++i)
        ASSERT_TRUE(renderer.uploadVideoFrame(42, second, 0.5, error)) << error;
    checkSecond();
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &nextView);
    EXPECT_EQ(firstView, nextView);
    project.image.source = "invalid shader";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_TRUE(renderer.hasVideo(42));
    checkSecond();
    EXPECT_FALSE(renderer.uploadVideoFrame(999, second, 0.5, error));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, SharedVideoHasIndependentFlipAndMipmapSamplers)
{
    const std::array<std::uint8_t, 16> first {
        255, 0, 0, 255, 255, 0, 0, 255,
        0, 0, 255, 255, 0, 0, 255, 255
    };
    ImageProject project;
    for (std::size_t i = 0; i < 2; ++i)
    {
        auto& channel = project.image.channels[i];
        channel.videoId = 123;
        channel.width = channel.height = 2;
        channel.videoFirstFrame = first;
    }
    project.image.channels[0].videoFlipY = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.channels[1].filter = ImageChannel::Filter::Mipmap;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = vec4(texture(iChannel0, vec2(0.25, 0.75)).r,
             texture(iChannel1, vec2(0.25, 0.75)).b,
             textureLod(iChannel1, vec2(0.5), 1.0).r, iChannelResolution[1].x / 2.0);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto sampled = pixel(renderer);
    EXPECT_EQ(sampled[0], 255);
    EXPECT_EQ(sampled[1], 255);
    EXPECT_NEAR(sampled[2], 128, 1);
    EXPECT_EQ(sampled[3], 255);
    project.image.channels[0].videoFlipY = false;
    project.image.channels[0].videoFirstFrame = {};
    project.image.channels[1].videoFirstFrame = {};
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer)[0], 0);
    project.image.channels[0].videoId = 456;
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_TRUE(renderer.hasVideo(123));
    EXPECT_FALSE(renderer.hasVideo(456));
    EXPECT_EQ(pixel(renderer)[0], 0);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, DefaultFramebufferCaptureIsTopFirstAndRestoresReadState)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 8, 16, 8);
    glClearColor(0, 1, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);

    GLuint framebuffer = 0, buffer = 0;
    glReadBuffer(GL_FRONT);
    GLint initialReadBuffer = 0;
    glGetIntegerv(GL_READ_BUFFER, &initialReadBuffer);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 19);
    glPixelStorei(GL_PACK_SKIP_ROWS, 2);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 3);

    Ftoy::Render::CapturedImage image;
    std::string error;
    ASSERT_TRUE(Ftoy::Platform::captureFramebuffer(16, 16, image, error)) << error;
    ASSERT_EQ(image.pixels.size(), 16u * 16u * 4u);
    EXPECT_EQ(image.width, 16);
    EXPECT_EQ(image.height, 16);
    EXPECT_EQ((std::array<unsigned char, 4>{image.pixels[0], image.pixels[1], image.pixels[2], image.pixels[3]}),
        (std::array<unsigned char, 4>{0, 255, 0, 255}));
    const auto bottom = 15u * 16u * 4u;
    EXPECT_EQ((std::array<unsigned char, 4>{image.pixels[bottom], image.pixels[bottom + 1],
        image.pixels[bottom + 2], image.pixels[bottom + 3]}), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    for (const auto [name, expected] : std::array<std::pair<GLenum, GLint>, 6>{{
        {GL_READ_FRAMEBUFFER_BINDING, static_cast<GLint>(framebuffer)},
        {GL_PIXEL_PACK_BUFFER_BINDING, static_cast<GLint>(buffer)},
        {GL_PACK_ALIGNMENT, 8}, {GL_PACK_ROW_LENGTH, 19}, {GL_PACK_SKIP_ROWS, 2}, {GL_PACK_SKIP_PIXELS, 3}}})
    {
        GLint value = 0;
        glGetIntegerv(name, &value);
        EXPECT_EQ(value, expected);
    }
    EXPECT_FALSE(Ftoy::Platform::captureFramebuffer(0, 16, image, error));
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    GLint readBuffer = 0;
    glGetIntegerv(GL_READ_BUFFER, &readBuffer);
    EXPECT_EQ(readBuffer, initialReadBuffer);
    glDeleteBuffers(1, &buffer);
    glDeleteFramebuffers(1, &framebuffer);
}

static ImageProject feedbackProject()
{
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[1].emplace();
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel2, vec2(0.5)).r + texture(iChannel0, vec2(0.5)).r + 1.0, 0, 0, 1);
})";
    project.buffers[0]->channels[0].buffer = 1;
    project.buffers[0]->channels[2].buffer = 0;
    project.buffers[1]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(2.0 * texture(iChannel0, vec2(0.5)).r, 0, 0, 1);
})";
    project.buffers[1]->channels[0].buffer = 0;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel0, vec2(0.5)).r / 32.0, 0, 0, 1);
})";
    project.image.channels[0].buffer = 1;
    return project;
}

TEST_F(ImageRendererTest, CaptureUsesCompletedTargetsAndPreservesFeedback)
{
    ImageRenderer renderer;
    Ftoy::Render::CapturedImage image;
    std::string error;
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 1.0, image, error));
    auto project = feedbackProject();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(5, 3, {}));
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1.0, image, error)) << error;
    EXPECT_EQ(image.width, 5);
    EXPECT_EQ(image.height, 3);
    ASSERT_EQ(image.pixels.size(), 60u);
    EXPECT_EQ(image.pixels[0], 255);
    EXPECT_EQ(image.pixels[3], 255);
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 0.5, image, error)) << error;
    EXPECT_EQ(image.width, 2);
    EXPECT_EQ(image.height, 1);
    EXPECT_NEAR(image.pixels[0], 16, 1);
    ASSERT_TRUE(renderer.render(5, 3, {}));
    EXPECT_NEAR(texturePixel(renderer.getBufferTexture(0), 5, 3)[0], 4.0f, 0.001f);
    renderer.restart();
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 1.0, image, error));
}

TEST_F(ImageRendererTest, CaptureOrientationScalingAndAvailableBuffers)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = R"(void mainImage(out vec4 c, in vec2 p) {
        c = vec4(p.x / 5.0, p.y / 3.0, 0.25, 0.0);
    })";
    for (int i = 0; i < 4; ++i)
    {
        project.buffers[i].emplace();
        project.buffers[i]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(" +
            std::to_string((i + 1) * 0.2) + ", -1.0, 2.0, 0.0); }";
    }
    std::string error;
    Ftoy::Render::CapturedImage image;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1, image, error));
    ASSERT_TRUE(renderer.render(5, 3, {}));
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 1, image, error)) << error;
    ASSERT_EQ(image.pixels.size(), 60u);
    EXPECT_NEAR(image.pixels[0], 26, 1);
    EXPECT_NEAR(image.pixels[1], 213, 1);
    EXPECT_NEAR(image.pixels[40], 26, 1);
    EXPECT_NEAR(image.pixels[41], 43, 1);
    EXPECT_EQ(image.pixels[3], 255);
    for (int i = 0; i < 4; ++i)
    {
        ASSERT_TRUE(renderer.capture(static_cast<Ftoy::Render::CaptureTarget>(i + 1), 1, image, error)) << error;
        EXPECT_NEAR(image.pixels[0], (i + 1) * 51, 1);
        EXPECT_EQ(image.pixels[1], 0);
        EXPECT_EQ(image.pixels[2], 255);
        EXPECT_EQ(image.pixels[3], 255);
    }
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 0.5, image, error)) << error;
    EXPECT_NEAR(image.pixels[0], 51, 1);
    EXPECT_EQ(image.pixels[1], 0);
    EXPECT_EQ(image.pixels[2], 255);
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 0.6, image, error)) << error;
    EXPECT_EQ(image.width, 3);
    EXPECT_EQ(image.height, 1);
    EXPECT_NEAR(image.pixels[0], 43, 2);
    EXPECT_NEAR(image.pixels[1], 128, 2);
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 0.00001, image, error)) << error;
    EXPECT_EQ(image.width, 1);
    EXPECT_EQ(image.height, 1);
    EXPECT_NEAR(image.pixels[0], 128, 2);
    for (const auto scale : {0.0, -1.0, 1.01, std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::quiet_NaN()})
        EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::Image, scale, image, error));
    EXPECT_FALSE(renderer.capture(static_cast<Ftoy::Render::CaptureTarget>(99), 1, image, error));
    project.buffers[1].reset();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::BufferB, 1, image, error));
    project.buffers[1].emplace();
    project.buffers[1]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0.5); }";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    renderer.render(5, 3, {}, false);
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::BufferB, 1, image, error));
    project.image.source = "invalid";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 1, image, error)) << error;
    renderer.render(7, 3, {}, false);
    EXPECT_FALSE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1, image, error));
    EXPECT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 1, image, error)) << error;
}

TEST_F(ImageRendererTest, CaptureRestoresGlState)
{
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }", {}, error)) << error;
    ASSERT_TRUE(renderer.render(5, 3, {}));
    GLuint framebuffers[2]{}, texture = 0, buffers[2]{};
    glGenFramebuffers(2, framebuffers);
    glGenTextures(1, &texture);
    glGenBuffers(2, buffers);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[0]);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffers[1]);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 9);
    glPixelStorei(GL_PACK_SKIP_ROWS, 2);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 3);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_FRAMEBUFFER_SRGB);
    Ftoy::Render::CapturedImage image;
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 0.5, image, error)) << error;
    for (const auto [name, expected] : std::array<std::pair<GLenum, GLint>, 9>{{
             {GL_READ_FRAMEBUFFER_BINDING, static_cast<GLint>(framebuffers[0])},
             {GL_DRAW_FRAMEBUFFER_BINDING, static_cast<GLint>(framebuffers[1])},
             {GL_TEXTURE_BINDING_2D, static_cast<GLint>(texture)},
             {GL_PIXEL_PACK_BUFFER_BINDING, static_cast<GLint>(buffers[0])},
             {GL_PIXEL_UNPACK_BUFFER_BINDING, static_cast<GLint>(buffers[1])},
             {GL_PACK_ALIGNMENT, 8}, {GL_PACK_ROW_LENGTH, 9}, {GL_PACK_SKIP_ROWS, 2}, {GL_PACK_SKIP_PIXELS, 3}}})
    {
        GLint actual = 0;
        glGetIntegerv(name, &actual);
        EXPECT_EQ(actual, expected);
    }
    EXPECT_TRUE(glIsEnabled(GL_SCISSOR_TEST));
    EXPECT_TRUE(glIsEnabled(GL_FRAMEBUFFER_SRGB));
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(2, buffers);
    glDeleteTextures(1, &texture);
    glDeleteFramebuffers(2, framebuffers);
}

TEST_F(ImageRendererTest, CaptureReadsLatestPingPongSideWithoutAdvancing)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->channels[0].buffer = 0;
    project.buffers[0]->source = R"(void mainImage(out vec4 c, in vec2 p) {
        c = vec4(texelFetch(iChannel0, ivec2(0), 0).r + 0.2, 0, 0, 1);
    })";
    project.image.channels[0].buffer = 0;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = texelFetch(iChannel0, ivec2(0), 0); }";
    std::string error;
    Ftoy::Render::CapturedImage image;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(2, 2, {}));
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1, image, error)) << error;
    EXPECT_NEAR(image.pixels[0], 51, 1);
    ASSERT_TRUE(renderer.render(2, 2, {}));
    for (int i = 0; i < 2; ++i)
    {
        EXPECT_FALSE(renderer.render(2, 2, {}, false));
        ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1, image, error)) << error;
        EXPECT_NEAR(image.pixels[0], 102, 1);
        ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::Image, 0.5, image, error)) << error;
        EXPECT_NEAR(image.pixels[0], 102, 1);
    }
    ASSERT_TRUE(renderer.render(2, 2, {}));
    ASSERT_TRUE(renderer.capture(Ftoy::Render::CaptureTarget::BufferA, 1, image, error)) << error;
    EXPECT_NEAR(image.pixels[0], 153, 1);
}

TEST_F(ImageRendererTest, ChannelSamplersUseDesktopTypes)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.channels[1].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    project.image.channels[1].width = project.image.channels[1].height = 1;
    for (auto& face : project.image.channels[1].pixels)
        face = {0, 0, 0, 255};
    project.image.channels[2].kind = Ftoy::Render::StaticMediaKind::Volume;
    project.image.channels[2].width = project.image.channels[2].height = project.image.channels[2].depth = 1;
    project.image.channels[2].pixels[0] = {0, 0, 0, 255};
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, p) + "
                           "texture(iChannel1, vec3(p, 1)) + texture(iChannel2, vec3(p, 0)); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    ASSERT_NE(program, 0);
    std::array<GLuint, 2> shaders {};
    GLsizei count = 0;
    glGetAttachedShaders(static_cast<GLuint>(program), shaders.size(), &count, shaders.data());
    bool found = false;
    for (GLsizei i = 0; i < count; ++i)
    {
        GLint type = 0;
        glGetShaderiv(shaders[i], GL_SHADER_TYPE, &type);
        if (type != GL_FRAGMENT_SHADER)
            continue;
        GLint length = 0;
        glGetShaderiv(shaders[i], GL_SHADER_SOURCE_LENGTH, &length);
        std::string source(static_cast<std::size_t>(length), '\0');
        glGetShaderSource(shaders[i], length, nullptr, source.data());
        EXPECT_NE(source.find("uniform sampler2D "), std::string::npos) << source;
        EXPECT_NE(source.find("uniform samplerCube "), std::string::npos) << source;
        EXPECT_NE(source.find("uniform sampler3D "), std::string::npos) << source;
        found = true;
    }
    EXPECT_TRUE(found);
}

TEST_F(ImageRendererTest, BufferSamplingPreservesSignedAndHdrValues)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(-0.5, 2.0, 0.50390625, 1.0); }";
    project.image.channels[0].buffer = 0;
    project.image.source = R"(void mainImage(out vec4 c, in vec2 p) {
        vec4 v = texelFetch(iChannel0, ivec2(0), 0);
        c = vec4((v.r + 1.0) / 4.0, v.g / 4.0, fract(v.b * 32.0), 1.0);
    })";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto result = pixel(renderer);
    EXPECT_NEAR(result[0], 32, 1);
    EXPECT_NEAR(result[1], 128, 1);
    EXPECT_NEAR(result[2], 32, 1);
    EXPECT_EQ(result[3], 255);
}

TEST_F(ImageRendererTest, FeedbackOrderResetResizeAndPause)
{
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(feedbackProject(), error)) << error;
    const std::array<float, 3> expectedA{1, 4, 13};
    const std::array<float, 3> expectedB{2, 8, 26};
    for (std::size_t index = 0; index < expectedA.size(); ++index)
    {
        ASSERT_TRUE(renderer.render(1, 1, {}));
        EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], expectedA[index]);
        EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], expectedB[index]);
        EXPECT_NEAR(texturePixel(renderer.getTexture())[0], expectedB[index] / 32.0f, 1.0f / 255.0f);
    }
    EXPECT_FALSE(renderer.render(1, 1, {}, false));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 13);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 26);
    EXPECT_FALSE(renderer.render(0, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 13);
    renderer.restart();
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 1);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 2);
    ASSERT_TRUE(renderer.render(2, 2, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0), 2, 2)[0], 1);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1), 2, 2)[0], 2);
    EXPECT_NEAR(texturePixel(renderer.getTexture(), 2, 2)[0], 2.0f / 32.0f, 1.0f / 255.0f);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, RecompilePreservesHistoryAndReactivationClearsIt)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->channels[0].buffer = 0;
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel0, vec2(0.5)).r + 1.0, 0, 0, 1);
})";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 1);

    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel0, vec2(0.5)).r + 2.0, 0, 0, 1);
})";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 3);

    const auto savedPass = *project.buffers[0];
    project.buffers[0].reset();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(renderer.getBufferTexture(0), 0u);
    ASSERT_TRUE(renderer.render(1, 1, {}));
    project.buffers[0] = savedPass;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 2);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, ReaddedGenerationsReplaceOnlyTheirHistoriesAfterSuccessfulCompile)
{
    ImageProject project;
    for (int i = 0; i < 2; ++i)
    {
        project.buffers[i].emplace();
        project.buffers[i]->channels[0].buffer = i;
        project.buffers[i]->source = "void mainImage(out vec4 c,in vec2 p)"
            "{c=vec4(texture(iChannel0,vec2(0.5)).r+0.125,0,0,1);}";
    }
    project.cubeA.emplace();
    project.cubeA->channels[0].cubeA = true;
    project.cubeA->source = "void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d)"
        "{c=vec4(texture(iChannel0,d).r+0.125,0,0,1);}";
    project.image.channels[0].buffer = 0;
    project.image.channels[1].cubeA = true;
    project.image.channels[2].buffer = 1;
    project.image.source = "void mainImage(out vec4 c,in vec2 p)"
        "{c=vec4(texture(iChannel0,vec2(0.5)).r,texture(iChannel1,vec3(1,0,0)).r,"
        "texture(iChannel2,vec2(0.5)).r,1);}";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 32, 1);

    // Simulate removing and re-adding A and Cube A without publishing an intermediate compile.
    ++project.bufferGenerations[0];
    ++project.cubeGeneration;
    project.common = "invalid syntax";
    EXPECT_FALSE(renderer.compile(project, error));
    const auto retained = pixel(renderer);
    EXPECT_NEAR(retained[0], 64, 1);
    EXPECT_NEAR(retained[1], 64, 1);
    EXPECT_NEAR(retained[2], 64, 1);

    project.common.clear();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto replaced = pixel(renderer);
    EXPECT_NEAR(replaced[0], 32, 1);
    EXPECT_NEAR(replaced[1], 32, 1);
    EXPECT_NEAR(replaced[2], 96, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, FailedCommonCompilationPreservesAllPassesAndFeedback)
{
    ImageRenderer renderer;
    auto project = feedbackProject();
    project.common = "float increment() { return 1.0; }\n";
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel2, vec2(0.5)).r + texture(iChannel0, vec2(0.5)).r + increment(), 0, 0, 1);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    project.common = "float increment() { invalid syntax; }\n";
    project.image.channels[0].buffer = 0;
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Common"), std::string::npos) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 4);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 8);
    EXPECT_NEAR(texturePixel(renderer.getTexture())[0], 8.0f / 32.0f, 1.0f / 255.0f);
}

TEST_F(ImageRendererTest, FailedLaterPassDoesNotPublishEarlierCandidate)
{
    ImageRenderer renderer;
    auto project = feedbackProject();
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    project.buffers[0]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(99.0); }";
    project.buffers[1]->source = "void mainImage(out vec4 c, in vec2 p) { broken syntax; }";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Buffer B"), std::string::npos) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 4);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 8);
    EXPECT_NEAR(texturePixel(renderer.getTexture())[0], 8.0f / 32.0f, 1.0f / 255.0f);
}

TEST_F(ImageRendererTest, TimingSnapshotMatchesAcrossPasses)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(iTime, iTimeDelta, float(iFrame) / 10.0, iFrameRate / 100.0);
})";
    project.image.channels[0].buffer = 0;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    vec4 bufferTiming = texture(iChannel0, vec2(0.5));
    vec4 ownTiming = vec4(iTime, iTimeDelta, float(iFrame) / 10.0, iFrameRate / 100.0);
    vec4 difference = abs(bufferTiming - ownTiming);
    color = vec4(difference.xyz + difference.www, 1.0);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    for (int index = 0; index < 3; ++index)
    {
        if (index == 1)
        {
            frame.time = 0.25f;
            frame.delta = 0.25f;
            frame.rate = 4.0f;
            frame.frame = 1;
        }
        else if (index == 2)
        {
            renderer.restart();
            frame = {};
        }
        ASSERT_TRUE(renderer.render(1, 1, frame));
        const auto timing = texturePixel(renderer.getBufferTexture(0));
        EXPECT_FLOAT_EQ(timing[0], frame.time);
        EXPECT_FLOAT_EQ(timing[1], frame.delta);
        EXPECT_FLOAT_EQ(timing[2], static_cast<float>(frame.frame) / 10.0f);
        EXPECT_FLOAT_EQ(timing[3], frame.rate / 100.0f);
        const auto difference = texturePixel(renderer.getTexture());
        EXPECT_NEAR(difference[0], 0.0f, 1.0f / 255.0f);
        EXPECT_NEAR(difference[1], 0.0f, 1.0f / 255.0f);
        EXPECT_NEAR(difference[2], 0.0f, 1.0f / 255.0f);
    }
}

TEST_F(ImageRendererTest, BufferMipmapsReflectTheCurrentFrame)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(mod(floor(p.x) + floor(p.y), 2.0), float(iFrame) / 4.0, 0, 1);
})";
    project.image.channels[0].buffer = 0;
    project.image.channels[0].filter = ImageChannel::Filter::Mipmap;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = textureLod(iChannel0, vec2(0.5), 2.0);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    for (int index = 0; index < 2; ++index)
    {
        frame.frame = index;
        ASSERT_TRUE(renderer.render(4, 4, frame));
        const auto result = texturePixel(renderer.getTexture(), 4, 4);
        EXPECT_NEAR(result[0], 0.5f, 1.0f / 255.0f);
        EXPECT_NEAR(result[1], static_cast<float>(index) / 4.0f, 1.0f / 255.0f);
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, BufferSamplingStateIsIndependentPerChannel)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(floor(p.x) * 0.8, 0, 0, 1);
})";
    project.image.channels[0].buffer = 0;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.channels[1].buffer = 0;
    project.image.channels[1].filter = ImageChannel::Filter::Linear;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    vec2 uv = vec2(0.375, 0.5);
    color = vec4(texture(iChannel0, uv).r, texture(iChannel1, uv).r,
                 iChannelResolution[1].x * 0.25, 1);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(2, 1, {}));
    const auto result = texturePixel(renderer.getTexture(), 2, 1);
    EXPECT_NEAR(result[0], 0.0f, 1.0f / 255.0f);
    EXPECT_NEAR(result[1], 0.2f, 1.0f / 255.0f);
    EXPECT_NEAR(result[2], 0.5f, 1.0f / 255.0f);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, FallbackAndCustomUniformAreZero)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    ASSERT_TRUE(
        renderer.compile("uniform float custom;\nvoid mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, "
                         "vec2(0.5)) + vec4(custom + iChannelResolution[0].x + iChannelTime[0] + p.x * 0.0); }",
                         channels,
                         error))
        << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 0, 0, 255}));
}

TEST_F(ImageRendererTest, ManagedUniformLocationsAndValuesReachLinkedProgram)
{
    namespace Locations = Ftoy::Render::UniformLocations;
    const std::array<std::uint8_t, 4> videoPixel {64, 0, 0, 255};
    ImageProject project;
    auto& cube = project.image.channels[1];
    cube.kind = Ftoy::Render::StaticMediaKind::Cubemap;
    cube.width = cube.height = 1;
    for (auto& face : cube.pixels)
        face = {0, 128, 0, 255};
    auto& volume = project.image.channels[2];
    volume.kind = Ftoy::Render::StaticMediaKind::Volume;
    volume.width = volume.height = volume.depth = 1;
    volume.pixels[0] = {0, 0, 192, 255};
    auto& video = project.image.channels[3];
    video.videoId = 83;
    video.width = video.height = 1;
    video.videoFirstFrame = videoPixel;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    float error = length(iResolution - vec3(1.0)) + abs(iTime - 2.0) + abs(iTimeDelta - 0.25) +
        abs(iFrameRate - 4.0) + abs(iSampleRate - 44100.0) + abs(float(iFrame) - 7.0) +
        length(iMouse - vec4(1, 2, 3, 4)) + length(iDate - vec4(5, 6, 7, 8)) +
        abs(iChannelTime[3] - 0.5) + length(iChannelResolution[3] - vec3(1));
    vec4 a = texture(iChannel0, vec2(0.5));
    vec4 b = texture(iChannel1, vec3(1, 0, 0));
    vec4 d = texture(iChannel2, vec3(0.5));
    vec4 e = texture(iChannel3, vec2(0.5));
    c = vec4(e.r, b.g, d.b, 1.0 - error - a.r);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.uploadVideoFrame(83, videoPixel, 0.5, error)) << error;
    ImageFrame frame;
    frame.time = 2.0f;
    frame.delta = 0.25f;
    frame.rate = 4.0f;
    frame.frame = 7;
    frame.mouse = {1, 2, 3, 4};
    frame.date = {5, 6, 7, 8};
    ASSERT_TRUE(renderer.render(1, 1, frame));
    const auto result = texturePixel(renderer.getTexture());
    EXPECT_NEAR(result[0], 64.0f / 255.0f, 1.0f / 255.0f);
    EXPECT_NEAR(result[1], 128.0f / 255.0f, 1.0f / 255.0f);
    EXPECT_NEAR(result[2], 192.0f / 255.0f, 1.0f / 255.0f);
    EXPECT_NEAR(result[3], 1.0f, 1.0f / 255.0f);

    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    ASSERT_NE(program, 0);
    GLint count = 0;
    glGetProgramInterfaceiv(static_cast<GLuint>(program), GL_UNIFORM, GL_ACTIVE_RESOURCES, &count);
    std::vector<GLint> locations;
    constexpr GLenum property = GL_LOCATION;
    for (GLint i = 0; i < count; ++i)
    {
        GLint location = -1;
        glGetProgramResourceiv(static_cast<GLuint>(program), GL_UNIFORM, static_cast<GLuint>(i), 1, &property,
            1, nullptr, &location);
        locations.emplace_back(location);
    }
    for (const auto location : {Locations::Resolution, Locations::Time, Locations::TimeDelta,
             Locations::FrameRate, Locations::SampleRate, Locations::Frame, Locations::Mouse, Locations::Date,
             Locations::ChannelTime, Locations::ChannelResolution, Locations::Channel0, Locations::Channel1,
             Locations::Channel2, Locations::Channel3})
        EXPECT_NE(std::ranges::find(locations, location), locations.end()) << location;
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, PartiallyActiveArraysDoNotOverwriteCustomUniforms)
{
    const std::array<std::uint8_t, 4> videoPixel {0, 0, 0, 255};
    ImageProject project;
    auto& video = project.image.channels[1];
    video.videoId = 84;
    video.width = video.height = 1;
    video.videoFirstFrame = videoPixel;
    project.image.source = R"(
uniform vec4 custom;
uniform float customScalar;
void mainImage(out vec4 c, in vec2 p) {
    float error = abs(iChannelTime[1] - 0.25) + length(iChannelResolution[1] - vec3(1)) +
        length(custom) + abs(customScalar);
    c = vec4(error, custom.xyz);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.uploadVideoFrame(84, videoPixel, 0.25, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    const auto result = texturePixel(renderer.getTexture());
    for (const auto component : result)
        EXPECT_NEAR(component, 0.0f, 1.0f / 255.0f);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, UninitializedLocalsAndOutParametersStartAtZero)
{
    ImageRenderer renderer;
    ImageProject project;
    project.common = "void partial(out vec4 result) { result.x = 0.25; }\n";
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p)
{
    float scalar;
    vec2 vectorValue;
    float values[2];
    float alreadyInitialized = 0.5;
    vec4 partialResult;
    partial(partialResult);
    color = vec4(partialResult.x + scalar, alreadyInitialized + vectorValue.x,
                 values[1] + partialResult.y, 1.0);
}
)";
    const auto originalCommon = project.common;
    const auto originalImage = project.image.source;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(project.common, originalCommon);
    EXPECT_EQ(project.image.source, originalImage);
    const auto result = pixel(renderer);
    EXPECT_NEAR(result[0], 64, 1);
    EXPECT_NEAR(result[1], 128, 1);
    EXPECT_EQ(result[2], 0);
    EXPECT_EQ(result[3], 255);
}

struct ProgramStatisticsCalls
{
    PFNGLPROGRAMPARAMETERIPROC parameter = __glewProgramParameteri;
    PFNGLLINKPROGRAMPROC link = __glewLinkProgram;
    PFNGLGETPROGRAMIVPROC get = __glewGetProgramiv;
    PFNGLGETPROGRAMBINARYPROC binary = __glewGetProgramBinary;
    std::vector<GLuint> hinted;
    std::vector<GLuint> linked;
    std::vector<GLuint> sizeQueries;
    std::vector<GLuint> binaryQueries;
    std::size_t extractions = 0;
    std::size_t failedLinkIndex = std::numeric_limits<std::size_t>::max();
    bool syntheticBinary = false;
    ~ProgramStatisticsCalls();
};

static ProgramStatisticsCalls* programStatisticsCalls = nullptr;

static void GLAPIENTRY recordProgramParameter(const GLuint program, const GLenum name, const GLint value)
{
    assert(programStatisticsCalls != nullptr);
    auto& calls = *programStatisticsCalls;
    if (name == GL_PROGRAM_BINARY_RETRIEVABLE_HINT && value == GL_TRUE)
        calls.hinted.emplace_back(program);
    calls.parameter(program, name, value);
}

static void GLAPIENTRY recordProgramLink(const GLuint program)
{
    assert(programStatisticsCalls != nullptr);
    auto& calls = *programStatisticsCalls;
    EXPECT_NE(std::ranges::find(calls.hinted, program), calls.hinted.end());
    calls.linked.emplace_back(program);
    calls.link(program);
}

static void GLAPIENTRY recordProgramQuery(const GLuint program, const GLenum name, GLint* value)
{
    assert(programStatisticsCalls != nullptr);
    assert(value != nullptr);
    auto& calls = *programStatisticsCalls;
    if (name == GL_PROGRAM_BINARY_LENGTH)
    {
        calls.sizeQueries.emplace_back(program);
        const auto found = std::find(calls.linked.rbegin(), calls.linked.rend(), program);
        EXPECT_NE(found, calls.linked.rend());
        *value = found == calls.linked.rend() ? 0 : static_cast<GLint>(17 * (calls.linked.rend() - found));
        return;
    }
    if (name == GL_LINK_STATUS && calls.failedLinkIndex < calls.linked.size() &&
        program == calls.linked[calls.failedLinkIndex])
    {
        *value = GL_FALSE;
        calls.failedLinkIndex = std::numeric_limits<std::size_t>::max();
        return;
    }
    calls.get(program, name, value);
}

static void GLAPIENTRY recordProgramBinary(const GLuint program, const GLsizei size, GLsizei* written,
    GLenum* format, void* bytes)
{
    assert(programStatisticsCalls != nullptr);
    auto& calls = *programStatisticsCalls;
    ++calls.extractions;
    calls.binaryQueries.emplace_back(program);
    if (calls.syntheticBinary)
    {
        assert(written != nullptr);
        assert(format != nullptr);
        assert(bytes != nullptr);
        const auto found = std::find(calls.linked.rbegin(), calls.linked.rend(), program);
        EXPECT_NE(found, calls.linked.rend());
        EXPECT_GE(size, 3);
        const auto index = static_cast<std::uint8_t>(calls.linked.rend() - found - 1);
        const std::array<std::uint8_t, 3> payload {index, 0, 255};
        std::memcpy(bytes, payload.data(), payload.size());
        *written = 3;
        *format = 654321u + index;
        return;
    }
    calls.binary(program, size, written, format, bytes);
}

ProgramStatisticsCalls::~ProgramStatisticsCalls()
{
    __glewProgramParameteri = parameter;
    __glewLinkProgram = link;
    __glewGetProgramiv = get;
    __glewGetProgramBinary = binary;
    programStatisticsCalls = nullptr;
}

struct BinaryCaptureCalls
{
    PFNGLGETPROGRAMIVPROC get = __glewGetProgramiv;
    PFNGLGETPROGRAMBINARYPROC binary = __glewGetProgramBinary;
    std::vector<GLuint> sizeQueries;
    std::vector<GLuint> extractions;
    ~BinaryCaptureCalls();
};

static BinaryCaptureCalls* binaryCaptureCalls = nullptr;

static void GLAPIENTRY fakeBinarySize(const GLuint program, const GLenum name, GLint* value)
{
    assert(binaryCaptureCalls != nullptr);
    assert(value != nullptr);
    EXPECT_EQ(name, GL_PROGRAM_BINARY_LENGTH);
    binaryCaptureCalls->sizeQueries.emplace_back(program);
    *value = program == 1 ? 0 : program == 2 ? -1 : 6;
}

static void GLAPIENTRY fakeBinaryData(const GLuint program, const GLsizei size, GLsizei* written,
    GLenum* format, void* bytes)
{
    assert(binaryCaptureCalls != nullptr);
    assert(written != nullptr);
    assert(format != nullptr);
    assert(bytes != nullptr);
    binaryCaptureCalls->extractions.emplace_back(program);
    EXPECT_EQ(size, 6);
    *format = 123456u + program;
    *written = program == 3 ? 0 : program == 4 ? 3 : program == 5 ? 7 : program == 6 ? -1 : 6;
    const std::array<std::uint8_t, 6> payload {static_cast<std::uint8_t>(program), 0, 255, 9, 8, 7};
    std::memcpy(bytes, payload.data(), payload.size());
}

BinaryCaptureCalls::~BinaryCaptureCalls()
{
    __glewGetProgramiv = get;
    __glewGetProgramBinary = binary;
    binaryCaptureCalls = nullptr;
}

TEST_F(ImageRendererTest, SyntheticProgramBinariesHandleCapabilitiesAndReturnedLengths)
{
    BinaryCaptureCalls calls;
    binaryCaptureCalls = &calls;
    __glewGetProgramiv = fakeBinarySize;
    __glewGetProgramBinary = fakeBinaryData;
    const std::array<unsigned, 8> programs {1, 2, 3, 4, 0, 5, 6, 7};
    EXPECT_TRUE(Ftoy::Render::captureProgramBinaries(programs, 0).empty());
    EXPECT_TRUE(Ftoy::Render::captureProgramBinaries(programs, -1).empty());
    EXPECT_TRUE(calls.sizeQueries.empty());
    EXPECT_TRUE(calls.extractions.empty());
    const auto binaries = Ftoy::Render::captureProgramBinaries(programs, 1);
    ASSERT_EQ(binaries.size(), programs.size());
    EXPECT_EQ(calls.sizeQueries, (std::vector<GLuint>{1, 2, 3, 4, 5, 6, 7}));
    EXPECT_EQ(calls.extractions, (std::vector<GLuint>{3, 4, 5, 6, 7}));
    for (const auto index : {0, 1, 2, 4, 5, 6})
        EXPECT_TRUE(binaries[index].bytes.empty());
    EXPECT_EQ(binaries[3].format, 123460u);
    EXPECT_EQ(binaries[3].bytes, (std::vector<std::uint8_t>{4, 0, 255}));
    EXPECT_EQ(binaries[7].format, 123463u);
    EXPECT_EQ(binaries[7].bytes, (std::vector<std::uint8_t>{7, 0, 255, 9, 8, 7}));
}

TEST_F(ImageRendererTest, BinaryStatisticsQueryOnlyPublishedProgramsInPassOrder)
{
    ProgramStatisticsCalls calls;
    programStatisticsCalls = &calls;
    __glewProgramParameteri = recordProgramParameter;
    __glewLinkProgram = recordProgramLink;
    __glewGetProgramiv = recordProgramQuery;
    __glewGetProgramBinary = recordProgramBinary;
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[1].emplace().source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    project.buffers[3].emplace().source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    project.cubeA.emplace().source = "void mainCubemap(out vec4 c, vec2 p, vec3 o, vec3 d) { c = vec4(1); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0); }";
    project.volumeA.emplace().source = "void mainVolume(out vec4 c, vec3 p) { c = vec4(1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_EQ(calls.linked.size(), 6u);
    EXPECT_EQ(renderer.getInternalBinarySizes(), (std::vector<std::size_t>{17, 34, 51, 68, 85, 102}));
    EXPECT_EQ(calls.sizeQueries, calls.linked);
    EXPECT_EQ(calls.extractions, 0u);
}

TEST_F(ImageRendererTest, PublicationWithoutRequestedBinariesDoesNotRetrieveThem)
{
    ProgramStatisticsCalls calls;
    programStatisticsCalls = &calls;
    __glewProgramParameteri = recordProgramParameter;
    __glewLinkProgram = recordProgramLink;
    __glewGetProgramiv = recordProgramQuery;
    __glewGetProgramBinary = recordProgramBinary;
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    std::string error;
    const auto generation = renderer.submitPreparation(project);
    const auto prepared = renderer.waitPreparation(generation);
    ASSERT_TRUE(prepared.has_value());
    std::vector<Ftoy::Render::ProgramBinary> binaries;
    ASSERT_TRUE(renderer.publishPrepared(project, *prepared, error, nullptr, nullptr, nullptr, &binaries, false))
        << error;
    EXPECT_TRUE(binaries.empty());
    ASSERT_TRUE(renderer.publishPrepared(project, *prepared, error, nullptr, nullptr, nullptr, nullptr, true))
        << error;
    EXPECT_TRUE(calls.sizeQueries.empty());
    EXPECT_TRUE(calls.binaryQueries.empty());
}

TEST_F(ImageRendererTest, FailedPublicationCapturesOnlyCurrentLinkedCandidatesAndRetainsPreview)
{
    ProgramStatisticsCalls calls;
    programStatisticsCalls = &calls;
    __glewProgramParameteri = recordProgramParameter;
    __glewLinkProgram = recordProgramLink;
    __glewGetProgramiv = recordProgramQuery;
    __glewGetProgramBinary = recordProgramBinary;
    ImageRenderer renderer;
    ImageProject previous;
    previous.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(previous, error)) << error;
    const auto previousPixel = pixel(renderer);
    ASSERT_EQ(previousPixel[0], 255);
    ASSERT_EQ(previousPixel[1], 0);
    const auto previousProgram = calls.linked.back();
    ImageProject next;
    next.buffers[0].emplace().source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    next.buffers[2].emplace().source = next.buffers[0]->source;
    next.image.source = next.buffers[0]->source;
    calls.syntheticBinary = true;
    GLint formats = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    for (const auto failPreparation : {true, false})
    {
        const auto generation = renderer.submitPreparation(next);
        auto prepared = renderer.waitPreparation(generation);
        ASSERT_TRUE(prepared.has_value());
        ASSERT_EQ(prepared->shaders.size(), 3u);
        const auto firstCandidateIndex = calls.linked.size();
        if (failPreparation)
            prepared->shaders[1].error = "synthetic preparation failure";
        else
            calls.failedLinkIndex = firstCandidateIndex + 1;
        calls.sizeQueries.clear();
        calls.binaryQueries.clear();
        std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
        std::vector<Ftoy::Render::ProgramBinary> binaries;
        bool shaderFailure = false;
        ASSERT_FALSE(renderer.publishPrepared(next, *prepared, error, &diagnostics, nullptr, &shaderFailure,
            &binaries, false));
        EXPECT_TRUE(shaderFailure);
        EXPECT_EQ(pixel(renderer), previousPixel);
        ASSERT_EQ(calls.linked.size(), firstCandidateIndex + (failPreparation ? 2u : 3u));
        if (formats > 0)
        {
            const auto first = calls.linked[firstCandidateIndex];
            const auto last = calls.linked.back();
            EXPECT_EQ(calls.binaryQueries, (std::vector<GLuint>{first, last}));
            EXPECT_EQ(calls.sizeQueries, calls.binaryQueries);
            EXPECT_EQ(std::ranges::find(calls.binaryQueries, previousProgram), calls.binaryQueries.end());
            ASSERT_EQ(binaries.size(), 3u);
            EXPECT_EQ(binaries[0].bytes,
                (std::vector<std::uint8_t>{static_cast<std::uint8_t>(firstCandidateIndex), 0, 255}));
            EXPECT_TRUE(binaries[1].bytes.empty());
            EXPECT_EQ(binaries[2].bytes,
                (std::vector<std::uint8_t>{static_cast<std::uint8_t>(calls.linked.size() - 1), 0, 255}));
        }
        else
        {
            EXPECT_TRUE(binaries.empty());
            EXPECT_TRUE(calls.binaryQueries.empty());
        }
        calls.failedLinkIndex = std::numeric_limits<std::size_t>::max();
        renderer.invalidatePreparation();
        calls.sizeQueries.clear();
        calls.binaryQueries.clear();
        EXPECT_FALSE(renderer.publishPrepared(next, *prepared, error, &diagnostics, nullptr, &shaderFailure,
            &binaries, true));
        EXPECT_TRUE(binaries.empty());
        EXPECT_TRUE(calls.sizeQueries.empty());
        EXPECT_TRUE(calls.binaryQueries.empty());
        EXPECT_EQ(pixel(renderer), previousPixel);
    }
}

TEST_F(ImageRendererTest, ReportsInternalBinarySizesForPublishedPrograms)
{
    ImageRenderer renderer;
    EXPECT_TRUE(renderer.getInternalBinarySizes().empty());
    ImageProject project;
    project.buffers[2].emplace();
    project.buffers[2]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(p, 0, 1); }";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    std::string error;
    for (const bool spirv : {false, true})
    {
        if (spirv && !renderer.getSpirvSupported())
            continue;
        renderer.setSpirvEnabled(spirv);
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        EXPECT_EQ(renderer.getInternalBinarySizes().size(), 2u);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }
    project.buffers[2].reset();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(renderer.getInternalBinarySizes().size(), 1u);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CapturesOnlyRequestedCurrentProgramBinaries)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[2].emplace();
    project.buffers[2]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(p, 0, 1); }";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    std::vector<Ftoy::Render::ProgramBinary> binaries;
    bool shaderFailure = false;
    const auto generation = renderer.submitPreparation(project);
    auto prepared = renderer.waitPreparation(generation);
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(renderer.publishPrepared(project, *prepared, error, &diagnostics, nullptr, &shaderFailure,
        &binaries, false)) << error;
    EXPECT_TRUE(binaries.empty());
    ASSERT_TRUE(renderer.publishPrepared(project, *prepared, error, &diagnostics, nullptr, &shaderFailure,
        &binaries, true)) << error;
    const auto sizes = renderer.getInternalBinarySizes();
    ASSERT_EQ(sizes.size(), 2u);
    GLint formats = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (formats > 0)
    {
        ASSERT_EQ(binaries.size(), 2u);
        for (std::size_t index = 0; index < sizes.size(); ++index)
            EXPECT_LE(binaries[index].bytes.size(), sizes[index]);
    }
    else
        EXPECT_TRUE(binaries.empty());
    ASSERT_EQ(prepared->shaders.size(), 2u);
    prepared->shaders[1].error = "preparation failed for Image";
    EXPECT_FALSE(renderer.publishPrepared(project, *prepared, error, &diagnostics, nullptr, &shaderFailure,
        &binaries, false));
    EXPECT_TRUE(shaderFailure);
    if (formats > 0)
    {
        ASSERT_EQ(binaries.size(), 2u);
        EXPECT_TRUE(binaries[1].bytes.empty());
        EXPECT_LE(binaries[0].bytes.size(), sizes[0]);
    }
    else
        EXPECT_TRUE(binaries.empty());
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

struct TimerQueryCalls
{
    PFNGLGETQUERYIVPROC getQuery = __glewGetQueryiv;
    PFNGLGENQUERIESPROC generate = __glewGenQueries;
    PFNGLDELETEQUERIESPROC remove = __glewDeleteQueries;
    PFNGLBEGINQUERYPROC begin = __glewBeginQuery;
    PFNGLENDQUERYPROC end = __glewEndQuery;
    PFNGLGETQUERYOBJECTIVPROC available = __glewGetQueryObjectiv;
    PFNGLGETQUERYOBJECTUI64VPROC result = __glewGetQueryObjectui64v;
    PFNGLUSEPROGRAMPROC use = __glewUseProgram;
    PFNGLCLIENTWAITSYNCPROC clientWait = __glewClientWaitSync;
    PFNGLWAITSYNCPROC wait = __glewWaitSync;
    PFNGLFRAMEBUFFERTEXTURE2DPROC attachment2d = __glewFramebufferTexture2D;
    PFNGLFRAMEBUFFERTEXTURELAYERPROC attachmentLayer = __glewFramebufferTextureLayer;
    struct Slot
    {
        GLuint id = 0;
        bool pending = false;
        bool ready = false;
        bool checked = false;
        GLuint64 value = 600500000;
    };
    std::vector<Slot> slots;
    std::vector<GLuint> begins, results, checks;
    std::vector<GLuint> programs;
    std::vector<char> events;
    GLuint active = 0;
    GLuint primitiveQuery = 0;
    std::size_t generations = 0, deletions = 0;
    std::size_t setupAttachments = 0, timedAttachments = 0;
    bool supported = true, recordDraws = false, suppressRaster = false, inRender = false;
    bool rasterDiscardWasEnabled = glIsEnabled(GL_RASTERIZER_DISCARD) == GL_TRUE;
    explicit TimerQueryCalls(bool supported = true);
    ~TimerQueryCalls();
    Slot& find(GLuint id);
};

static TimerQueryCalls* timerQueryCalls = nullptr;

TimerQueryCalls::Slot& TimerQueryCalls::find(const GLuint id)
{
    const auto found = std::ranges::find(slots, id, &Slot::id);
    assert(found != slots.end());
    return *found;
}

static void GLAPIENTRY fakeTimerGetQuery(const GLenum target, const GLenum name, GLint* value)
{
    assert(timerQueryCalls != nullptr);
    assert(value != nullptr);
    EXPECT_EQ(target, GL_TIME_ELAPSED);
    EXPECT_EQ(name, GL_QUERY_COUNTER_BITS);
    *value = timerQueryCalls->supported ? 64 : 0;
}

static void GLAPIENTRY fakeTimerGenerate(const GLsizei count, GLuint* ids)
{
    assert(timerQueryCalls != nullptr);
    assert(ids != nullptr);
    auto& calls = *timerQueryCalls;
    ++calls.generations;
    for (auto i = 0; i < count; ++i)
    {
        ids[i] = 1000u + static_cast<GLuint>(i);
        calls.slots.emplace_back(TimerQueryCalls::Slot{.id = ids[i]});
    }
}

static void GLAPIENTRY fakeTimerDelete(const GLsizei count, const GLuint* ids)
{
    assert(timerQueryCalls != nullptr);
    assert(ids != nullptr);
    auto& calls = *timerQueryCalls;
    ++calls.deletions;
    if (calls.supported)
    {
        EXPECT_EQ(static_cast<std::size_t>(count), calls.slots.size());
        for (auto i = 0; i < count; ++i)
            EXPECT_EQ(ids[i], calls.slots[static_cast<std::size_t>(i)].id);
    }
    else
        for (auto i = 0; i < count; ++i)
            EXPECT_EQ(ids[i], 0u);
}

static void GLAPIENTRY fakeTimerBegin(const GLenum target, const GLuint id)
{
    assert(timerQueryCalls != nullptr);
    auto& calls = *timerQueryCalls;
    EXPECT_EQ(target, GL_TIME_ELAPSED);
    EXPECT_EQ(calls.active, 0u);
    auto& slot = calls.find(id);
    EXPECT_FALSE(slot.pending);
    slot.pending = true;
    slot.ready = false;
    slot.checked = false;
    calls.active = id;
    calls.begins.emplace_back(id);
    calls.events.emplace_back('B');
    if (calls.primitiveQuery != 0)
        calls.begin(GL_PRIMITIVES_GENERATED, calls.primitiveQuery);
}

static void GLAPIENTRY fakeTimerEnd(const GLenum target)
{
    assert(timerQueryCalls != nullptr);
    auto& calls = *timerQueryCalls;
    EXPECT_EQ(target, GL_TIME_ELAPSED);
    EXPECT_NE(calls.active, 0u);
    if (calls.primitiveQuery != 0)
        calls.end(GL_PRIMITIVES_GENERATED);
    calls.active = 0;
    calls.events.emplace_back('E');
}

static void GLAPIENTRY fakeTimerAvailable(const GLuint id, const GLenum name, GLint* value)
{
    assert(timerQueryCalls != nullptr);
    assert(value != nullptr);
    auto& calls = *timerQueryCalls;
    EXPECT_EQ(name, GL_QUERY_RESULT_AVAILABLE);
    auto& slot = calls.find(id);
    EXPECT_TRUE(slot.pending);
    EXPECT_NE(calls.active, id);
    slot.checked = slot.ready;
    *value = slot.ready ? GL_TRUE : GL_FALSE;
    calls.checks.emplace_back(id);
}

static void GLAPIENTRY fakeTimerResult(const GLuint id, const GLenum name, GLuint64* value)
{
    assert(timerQueryCalls != nullptr);
    assert(value != nullptr);
    auto& calls = *timerQueryCalls;
    EXPECT_EQ(name, GL_QUERY_RESULT);
    auto& slot = calls.find(id);
    EXPECT_TRUE(slot.pending);
    EXPECT_TRUE(slot.ready);
    EXPECT_TRUE(slot.checked);
    *value = slot.value;
    slot.pending = false;
    slot.checked = false;
    calls.results.emplace_back(id);
}

static void GLAPIENTRY recordTimerProgram(const GLuint program)
{
    assert(timerQueryCalls != nullptr);
    auto& calls = *timerQueryCalls;
    if (calls.recordDraws && program != 0)
    {
        calls.events.emplace_back('D');
        calls.programs.emplace_back(program);
        if (calls.suppressRaster)
            glEnable(GL_RASTERIZER_DISCARD);
    }
    calls.use(program);
}

static GLenum GLAPIENTRY recordTimerClientWait(const GLsync sync, const GLbitfield flags, const GLuint64 timeout)
{
    assert(timerQueryCalls != nullptr);
    EXPECT_FALSE(timerQueryCalls->inRender);
    return timerQueryCalls->clientWait(sync, flags, timeout);
}

static void GLAPIENTRY recordTimerWait(const GLsync sync, const GLbitfield flags, const GLuint64 timeout)
{
    assert(timerQueryCalls != nullptr);
    EXPECT_FALSE(timerQueryCalls->inRender);
    timerQueryCalls->wait(sync, flags, timeout);
}

static void GLAPIENTRY recordTimerAttachment2d(const GLenum target, const GLenum attachment,
    const GLenum textureTarget, const GLuint texture, const GLint level)
{
    assert(timerQueryCalls != nullptr);
    auto& calls = *timerQueryCalls;
    if (calls.recordDraws)
        ++(calls.active ? calls.timedAttachments : calls.setupAttachments);
    calls.attachment2d(target, attachment, textureTarget, texture, level);
}

static void GLAPIENTRY recordTimerAttachmentLayer(const GLenum target, const GLenum attachment,
    const GLuint texture, const GLint level, const GLint layer)
{
    assert(timerQueryCalls != nullptr);
    auto& calls = *timerQueryCalls;
    if (calls.recordDraws)
        ++(calls.active ? calls.timedAttachments : calls.setupAttachments);
    calls.attachmentLayer(target, attachment, texture, level, layer);
}

TimerQueryCalls::TimerQueryCalls(const bool supported) : supported(supported)
{
    timerQueryCalls = this;
    __glewGetQueryiv = fakeTimerGetQuery;
    __glewGenQueries = fakeTimerGenerate;
    __glewDeleteQueries = fakeTimerDelete;
    __glewBeginQuery = fakeTimerBegin;
    __glewEndQuery = fakeTimerEnd;
    __glewGetQueryObjectiv = fakeTimerAvailable;
    __glewGetQueryObjectui64v = fakeTimerResult;
    __glewUseProgram = recordTimerProgram;
    __glewClientWaitSync = recordTimerClientWait;
    __glewWaitSync = recordTimerWait;
    __glewFramebufferTexture2D = recordTimerAttachment2d;
    __glewFramebufferTextureLayer = recordTimerAttachmentLayer;
}

TimerQueryCalls::~TimerQueryCalls()
{
    if (primitiveQuery != 0)
        remove(1, &primitiveQuery);
    __glewGetQueryiv = getQuery;
    __glewGenQueries = generate;
    __glewDeleteQueries = remove;
    __glewBeginQuery = begin;
    __glewEndQuery = end;
    __glewGetQueryObjectiv = available;
    __glewGetQueryObjectui64v = result;
    __glewUseProgram = use;
    __glewClientWaitSync = clientWait;
    __glewWaitSync = wait;
    __glewFramebufferTexture2D = attachment2d;
    __glewFramebufferTextureLayer = attachmentLayer;
    if (suppressRaster)
    {
        if (rasterDiscardWasEnabled)
            glEnable(GL_RASTERIZER_DISCARD);
        else
            glDisable(GL_RASTERIZER_DISCARD);
    }
    timerQueryCalls = nullptr;
}

TEST_F(ImageRendererTest, GpuTimerWrapsAllProjectPassesInOneQuery)
{
    TimerQueryCalls calls;
    {
        ImageRenderer renderer;
        ImageProject project;
        for (auto& buffer : project.buffers)
            buffer.emplace().source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        project.cubeA.emplace().source = "void mainCubemap(out vec4 c, vec2 p, vec3 o, vec3 d) { c = vec4(0); }";
        project.volumeA.emplace().source = "void mainVolume(out vec4 c, vec3 p) { c = vec4(0); }";
        project.sound.emplace().source = "vec2 mainSound(int s, float t) { return vec2(0); }";
        std::string error;
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        GLint primitiveBits = 0;
        calls.getQuery(GL_PRIMITIVES_GENERATED, GL_QUERY_COUNTER_BITS, &primitiveBits);
        if (primitiveBits >= 8)
        {
            calls.generate(1, &calls.primitiveQuery);
            ASSERT_NE(calls.primitiveQuery, 0u);
        }
        else
            std::cout << "GL_PRIMITIVES_GENERATED counter too narrow; checking pass ordering via intercepted calls.\n";
        calls.recordDraws = true;
        calls.suppressRaster = true;
        calls.inRender = true;
        EXPECT_TRUE(renderer.render(1, 1, {}, true, [&]
        {
            EXPECT_NE(calls.active, 0u);
            calls.events.emplace_back('S');
            EXPECT_TRUE(renderer.submitSound(0, {}, error)) << error;
        }));
        calls.inRender = false;
        calls.recordDraws = false;
        if (calls.primitiveQuery != 0)
        {
            GLuint64 primitives = 0;
            calls.result(calls.primitiveQuery, GL_QUERY_RESULT, &primitives);
            EXPECT_EQ(primitives, 4u + 6u + 128u + 1u + 1u);
        }
        ASSERT_EQ(calls.begins.size(), 1u);
        ASSERT_EQ(calls.events.size(), 4u + 6u + 128u + 1u + 1u + 3u);
        EXPECT_EQ(calls.events.front(), 'B');
        EXPECT_EQ(calls.events.back(), 'E');
        EXPECT_EQ(calls.events[1u + 4u + 6u + 128u], 'S');
        EXPECT_GT(calls.setupAttachments, 0u);
        EXPECT_EQ(calls.timedAttachments, 4u + 6u + 128u + 1u);
        EXPECT_EQ(std::ranges::count(calls.events, 'D'), 4 + 6 + 128 + 1 + 1);
        ASSERT_EQ(calls.programs.size(), 4u + 6u + 128u + 1u + 1u);
        for (auto index = std::size_t { 1 }; index < 4; ++index)
            EXPECT_NE(calls.programs[index - 1], calls.programs[index]);
        EXPECT_TRUE(std::ranges::all_of(calls.programs | std::views::drop(4) | std::views::take(6),
            [&](const auto program) { return program == calls.programs[4]; }));
        EXPECT_TRUE(std::ranges::all_of(calls.programs | std::views::drop(10) | std::views::take(128),
            [&](const auto program) { return program == calls.programs[10]; }));
        EXPECT_NE(calls.programs[4], calls.programs[10]);
        EXPECT_NE(calls.programs[10], calls.programs[138]);
        EXPECT_NE(calls.programs[138], calls.programs[139]);
        EXPECT_EQ(calls.generations, 1u);
        EXPECT_EQ(calls.deletions, 0u);
    }
    EXPECT_EQ(calls.deletions, 1u);
}

TEST_F(ImageRendererTest, GpuTimerPoolNeverWaitsAndReusesOnlyRetiredQueries)
{
    TimerQueryCalls calls;
    {
        ImageRenderer renderer;
        EXPECT_EQ(calls.generations, 1u);
        ASSERT_FALSE(calls.slots.empty());
        calls.inRender = true;
        EXPECT_FALSE(renderer.render(1, 1, {}));
        EXPECT_FALSE(renderer.render(0, 1, {}));
        calls.inRender = false;
        EXPECT_TRUE(calls.begins.empty());
        ImageProject project;
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        std::string error;
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        calls.inRender = true;
        EXPECT_FALSE(renderer.render(0, 1, {}));
        for (auto index = std::size_t { 0 }; index < calls.slots.size(); ++index)
            ASSERT_TRUE(renderer.render(2, 2, {}));
        const auto full = calls.begins;
        ASSERT_EQ(full.size(), calls.slots.size());
        ASSERT_GE(calls.slots.size(), 3u);
        calls.slots[1].ready = true;
        for (auto index = std::size_t { 0 }; index < calls.slots.size() + 2; ++index)
            ASSERT_TRUE(renderer.render(2, 2, {}));
        EXPECT_EQ(calls.begins, full);
        EXPECT_TRUE(calls.results.empty());
        ASSERT_FALSE(calls.checks.empty());
        EXPECT_EQ(calls.checks.back(), full[0]);
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
        for (auto index = std::size_t { 0 }; index < 3; ++index)
            calls.slots[index].ready = true;
        EXPECT_FALSE(renderer.render(2, 2, {}, false));
        EXPECT_EQ(calls.results, (std::vector<GLuint>{full[0], full[1], full[2]}));
        ASSERT_TRUE(renderer.getGpuFrameTimeMs().has_value());
        EXPECT_DOUBLE_EQ(*renderer.getGpuFrameTimeMs(), 600.5);
        for (auto index = std::size_t { 0 }; index < 3; ++index)
            ASSERT_TRUE(renderer.render(2, 2, {}));
        ASSERT_EQ(calls.begins.size(), full.size() + 3);
        EXPECT_TRUE(std::equal(full.begin(), full.begin() + 3, calls.begins.end() - 3));
        calls.inRender = false;
        auto failed = project;
        failed.image.source = "invalid shader";
        EXPECT_FALSE(renderer.compile(failed, error));
        ASSERT_TRUE(renderer.getGpuFrameTimeMs().has_value());
        EXPECT_DOUBLE_EQ(*renderer.getGpuFrameTimeMs(), 600.5);
        calls.inRender = true;
        renderer.restart();
        renderer.restart();
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
        ASSERT_TRUE(renderer.render(3, 3, {}));
        EXPECT_EQ(calls.begins.size(), full.size() + 3);
        calls.inRender = false;
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        auto replacement = project;
        replacement.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
        ASSERT_TRUE(renderer.compile(replacement, error)) << error;
        calls.inRender = true;
        for (auto& slot : calls.slots)
            slot.ready = true;
        EXPECT_FALSE(renderer.render(3, 3, {}, false));
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
        ASSERT_EQ(calls.results.size(), full.size() + 3);
        EXPECT_TRUE(std::equal(full.begin() + 3, full.end(), calls.results.begin() + 3));
        EXPECT_TRUE(std::equal(full.begin(), full.begin() + 3, calls.results.end() - 3));
        ASSERT_TRUE(renderer.render(3, 3, {}));
        calls.find(calls.begins.back()).ready = true;
        EXPECT_FALSE(renderer.render(3, 3, {}, false));
        ASSERT_TRUE(renderer.getGpuFrameTimeMs().has_value());
        EXPECT_DOUBLE_EQ(*renderer.getGpuFrameTimeMs(), 600.5);
        calls.inRender = false;
        EXPECT_EQ(calls.generations, 1u);
        EXPECT_EQ(calls.deletions, 0u);
    }
    EXPECT_EQ(calls.deletions, 1u);
}

TEST_F(ImageRendererTest, UnsupportedGpuTimerDoesNotAllocateOrMeasure)
{
    TimerQueryCalls calls(false);
    {
        ImageRenderer renderer;
        ImageProject project;
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        std::string error;
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        calls.inRender = true;
        EXPECT_TRUE(renderer.render(1, 1, {}));
        EXPECT_FALSE(renderer.render(1, 1, {}, false));
        calls.inRender = false;
        EXPECT_EQ(calls.generations, 0u);
        EXPECT_TRUE(calls.begins.empty());
        EXPECT_TRUE(calls.checks.empty());
        EXPECT_TRUE(calls.results.empty());
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
    }
    EXPECT_EQ(calls.deletions, 1u);
}

TEST_F(ImageRendererTest, GpuTimerRepeatedResetDiscardsOldAndInterveningResults)
{
    TimerQueryCalls calls;
    {
        ImageRenderer renderer;
        ImageProject project;
        project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
        std::string error;
        ASSERT_TRUE(renderer.compile(project, error)) << error;
        ASSERT_GE(calls.slots.size(), 4u);
        calls.inRender = true;
        for (auto index = 0; index < 3; ++index)
            ASSERT_TRUE(renderer.render(1, 1, {}));
        ASSERT_EQ(calls.begins.size(), 3u);
        const auto old = calls.begins;
        renderer.restart();
        calls.find(old[0]).ready = true;
        calls.find(old[1]).ready = true;
        EXPECT_FALSE(renderer.render(1, 1, {}, false));
        EXPECT_EQ(calls.results, (std::vector<GLuint>{old[0], old[1]}));
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
        ASSERT_TRUE(renderer.render(1, 1, {}));
        ASSERT_EQ(calls.begins.size(), 4u);
        const auto intervening = calls.begins.back();
        EXPECT_NE(intervening, old[2]);
        renderer.restart();
        calls.find(old[2]).ready = true;
        calls.find(intervening).value = 700500000;
        calls.find(intervening).ready = true;
        EXPECT_FALSE(renderer.render(1, 1, {}, false));
        EXPECT_EQ(calls.results, (std::vector<GLuint>{old[0], old[1], old[2], intervening}));
        EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
        ASSERT_TRUE(renderer.render(1, 1, {}));
        auto& fresh = calls.find(calls.begins.back());
        fresh.value = 900500000;
        fresh.ready = true;
        EXPECT_FALSE(renderer.render(1, 1, {}, false));
        ASSERT_TRUE(renderer.getGpuFrameTimeMs().has_value());
        EXPECT_DOUBLE_EQ(*renderer.getGpuFrameTimeMs(), 900.5);
        calls.inRender = false;
        EXPECT_EQ(calls.generations, 1u);
        EXPECT_EQ(calls.deletions, 0u);
    }
    EXPECT_EQ(calls.deletions, 1u);
}

TEST_F(ImageRendererTest, GpuFrameTimeIsCollectedWithoutWaitingAndResetOnRestart)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(p, 0, 1); }";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
    ASSERT_TRUE(renderer.render(16, 16, {}));
    EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
    // Synchronization is only in this test; the renderer itself must never wait.
    glFinish();
    EXPECT_FALSE(renderer.render(16, 16, {}, false));
    if (const auto elapsed = renderer.getGpuFrameTimeMs())
    {
        EXPECT_GE(*elapsed, 0.0);
        EXPECT_TRUE(std::isfinite(*elapsed));
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
    ASSERT_TRUE(renderer.render(16, 16, {}));
    renderer.restart();
    EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
    glFinish();
    EXPECT_FALSE(renderer.render(16, 16, {}, false));
    EXPECT_FALSE(renderer.getGpuFrameTimeMs().has_value());
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, FailedCompileKeepsPreviousProgram)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(1, 0, 0, 1); }", channels, error))
        << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    EXPECT_FALSE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { broken }", channels, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

TEST_F(ImageRendererTest, CompilerDiagnosticsMapToAuthoredSourcesAndClearAfterSuccess)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) {\n c = missingValue;\n}\n";
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    EXPECT_EQ(diagnostics.front().source, Ftoy::Render::ShaderSource::Image);
    EXPECT_EQ(diagnostics.front().line, 2u);
    EXPECT_FALSE(diagnostics.front().message.empty());

    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    project.common = "float commonFunction() {\n return missingValue;\n}\n";
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    EXPECT_EQ(diagnostics.front().source, Ftoy::Render::ShaderSource::Common);
    EXPECT_EQ(diagnostics.front().line, 2u);

    project.common.clear();
    ASSERT_TRUE(renderer.compile(project, error, &diagnostics)) << error;
    EXPECT_TRUE(error.empty());
    EXPECT_TRUE(diagnostics.empty());
}

TEST_F(ImageRendererTest, AngleDiagnosticsPreserveInvalidAuthoredSources)
{
    ImageRenderer renderer;
    ImageProject project;
    project.common = "// common stays untouched\nfloat helper() { return 1.0; }\n";
    project.image.source = "// image stays untouched\nvoid mainImage(out vec4 c, in vec2 p) {\n"
                           "    c = vec4(missingIdentifier);\n}\n";
    const auto originalCommon = project.common;
    const auto originalImage = project.image.source;
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    EXPECT_NE(error.find("ANGLE"), std::string::npos) << error;
    EXPECT_EQ(project.common, originalCommon);
    EXPECT_EQ(project.image.source, originalImage);
    EXPECT_TRUE(std::ranges::any_of(diagnostics, [](const auto& diagnostic)
    {
        return diagnostic.source == Ftoy::Render::ShaderSource::Image && diagnostic.line == 3 &&
               diagnostic.message.find("missingIdentifier") != std::string::npos;
    })) << error;
}

TEST_F(ImageRendererTest, CompilerDiagnosticsIncludeEachFailingPass)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[1].emplace();
    project.buffers[1]->source = "void mainImage(out vec4 c, in vec2 p) {\n c = bufferMissing;\n}";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) {\n c = imageMissing;\n}";
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    const auto contains = [&](const Ftoy::Render::ShaderSource source)
    {
        return std::any_of(diagnostics.begin(), diagnostics.end(), [&](const auto& diagnostic)
        {
            return diagnostic.source == source && diagnostic.line == 2u;
        });
    };
    EXPECT_TRUE(contains(Ftoy::Render::ShaderSource::BufferB)) << error;
    EXPECT_TRUE(contains(Ftoy::Render::ShaderSource::Image)) << error;
    EXPECT_EQ(error.find('\0'), std::string::npos);

    project.common = "float commonFunction() { return commonMissing; }";
    project.buffers[1]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    project.image.source = project.buffers[1]->source;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    const auto commonCount = diagnostics.size();
    for (const auto& diagnostic : diagnostics)
    {
        EXPECT_EQ(diagnostic.source, Ftoy::Render::ShaderSource::Common);
        EXPECT_EQ(diagnostic.line, 1u);
    }
    project.buffers[1].reset();
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    EXPECT_EQ(diagnostics.size(), commonCount);
}

TEST_F(ImageRendererTest, CompilerDiagnosticsIncludeMultipleErrorsInOnePass)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) {\n"
                           " float x = missingAlpha + missingAlpha;\n"
                           " float y = missingBeta;\n"
                           " c = vec4(x+y);\n"
                           "}";
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    for (const auto& diagnostic : diagnostics)
    {
        EXPECT_EQ(diagnostic.source, Ftoy::Render::ShaderSource::Image);
        EXPECT_NE(error.find(diagnostic.message), std::string::npos);
    }
    // Mesa reports two occurrences with the same text and distinct columns.
    if (error.find("2:2(12): error: `missingAlpha' undeclared") != std::string::npos &&
        error.find("2:2(27): error: `missingAlpha' undeclared") != std::string::npos)
    {
        const auto hasColumn = [&](const std::size_t column)
        {
            return std::any_of(diagnostics.begin(), diagnostics.end(), [&](const auto& diagnostic)
            {
                return diagnostic.line == 2 && diagnostic.column == column &&
                       diagnostic.message.find("missingAlpha") != std::string::npos;
            });
        };
        EXPECT_TRUE(hasColumn(12));
        EXPECT_TRUE(hasColumn(27));
    }
    if (error.find("2:3(12): error: `missingBeta' undeclared") != std::string::npos)
        EXPECT_TRUE(std::any_of(diagnostics.begin(), diagnostics.end(), [](const auto& diagnostic)
        {
            return diagnostic.line == 3 && diagnostic.column == 12 &&
                   diagnostic.message.find("missingBeta") != std::string::npos;
        }));
}

TEST_F(ImageRendererTest, RepeatedCommonDiagnosticsAreRetainedOncePerCompilerOccurrence)
{
    ImageRenderer renderer;
    ImageProject project;
    project.common = "float commonFunction() { return missingAlpha + missingAlpha; }";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    std::string error;
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;

    const auto message = std::string("error: `missingAlpha' undeclared");
    auto rawCount = std::size_t{};
    for (auto position = error.find(message); position != std::string::npos;
         position = error.find(message, position + message.size()))
        ++rawCount;
    const auto mappedCount = std::count_if(diagnostics.begin(), diagnostics.end(), [&](const auto& diagnostic)
    {
        return diagnostic.source == Ftoy::Render::ShaderSource::Common && diagnostic.line == 1 &&
               diagnostic.message == message;
    });
    EXPECT_EQ(static_cast<std::size_t>(mappedCount), rawCount) << error;

    const auto singlePassDiagnostics = diagnostics.size();
    project.buffers[0].emplace();
    project.buffers[0]->source = project.image.source;
    ASSERT_FALSE(renderer.compile(project, error, &diagnostics));
    EXPECT_EQ(diagnostics.size(), singlePassDiagnostics) << error;
}

TEST_F(ImageRendererTest, SamplesImageAndCubeFaces)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    channels[0].width = channels[0].height = 1;
    channels[0].pixels[0] = {10, 20, 30, 255};
    std::string error;
    ASSERT_TRUE(renderer.compile(
        "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5)); }", channels, error))
        << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{10, 20, 30, 255}));
    channels[0].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    for (int i = 0; i < 6; ++i)
        channels[0].pixels[i] = {static_cast<unsigned char>(20 + i * 30), 0, 0, 255};
    const std::array<std::string, 6> directions = {
        "vec3(1,0,0)", "vec3(-1,0,0)", "vec3(0,1,0)", "vec3(0,-1,0)", "vec3(0,0,1)", "vec3(0,0,-1)"};
    for (int i = 0; i < 6; ++i)
    {
        ASSERT_TRUE(
            renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, " + directions[i] + "); }",
                             channels,
                             error))
            << error;
        EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{static_cast<unsigned char>(20 + i * 30), 0, 0, 255}))
            << i;
    }
}

TEST_F(ImageRendererTest, UploadsPackedLogicalFormatsAndRestoresUnpackState)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    auto& channel = channels[0];
    channel.width = 3;
    channel.height = 2;
    channel.filter = ImageChannel::Filter::Nearest;
    channel.format.channels = 1;
    channel.pixels[0] = {10, 20, 30, 40, 50, 60};
    glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 7);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 2);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
    std::string error;
    const auto shader = "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5, 0.75)); }";
    ASSERT_TRUE(renderer.compile(shader, channels, error)) << error;
    GLint state = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &state); EXPECT_EQ(state, 8);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &state); EXPECT_EQ(state, 7);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &state); EXPECT_EQ(state, 1);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &state); EXPECT_EQ(state, 2);
    glGetIntegerv(GL_UNPACK_SWAP_BYTES, &state); EXPECT_EQ(state, GL_TRUE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{50, 0, 0, 255}));
    channel.width = channel.height = 1;
    channel.format.channels = 3;
    channel.pixels[0] = {11, 22, 33};
    ASSERT_TRUE(renderer.compile(shader, channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{11, 22, 33, 255}));
    channel.format.channels = 2;
    channel.format.componentType = Ftoy::Render::PixelFormat::ComponentType::UInt16;
    // Keep the 8-bit result away from a rounding boundary and retain distinct input bytes.
    const std::array<std::uint16_t, 2> values = {65535, 32900};
    channel.pixels[0].resize(sizeof(values));
    std::memcpy(channel.pixels[0].data(), values.data(), sizeof(values));
    ASSERT_TRUE(renderer.compile(shader, channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 128, 0, 255}));
    channel.pixels[0].pop_back();
    EXPECT_FALSE(renderer.compile(shader, channels, error));
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 128, 0, 255}));
}

TEST_F(ImageRendererTest, CubemapSamplerAlwaysClamps)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    channels[0].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    channels[0].repeat = true;
    channels[0].width = channels[0].height = 1;
    for (auto& face : channels[0].pixels)
        face = {255, 0, 0, 255};
    std::string error;
    ASSERT_TRUE(renderer.compile(
        "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec3(1,0,0)); }", channels, error))
        << error;
    pixel(renderer);
    GLint sampler = 0;
    glGetIntegeri_v(GL_SAMPLER_BINDING, 0, &sampler);
    ASSERT_NE(sampler, 0);
    for (const auto axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
    {
        GLint wrap = 0;
        glGetSamplerParameteriv(static_cast<GLuint>(sampler), axis, &wrap);
        EXPECT_EQ(wrap, GL_CLAMP_TO_EDGE);
    }
}

TEST_F(ImageRendererTest, CubeFacesUseFaceCoordinatesAndUniforms)
{
    ImageRenderer renderer;
    std::string error;
    ImageProject project;
    project.cubeA.emplace();
    project.cubeA->source = R"(
void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) {
    c = vec4(0.5 + 0.5*d, length(o) + abs(length(d)-1.0) +
        abs(iResolution.x-1024.0) + abs(iResolution.y-1024.0) + abs(iResolution.z-1.0) +
        abs(fract(p.x)-0.5) + abs(fract(p.y)-0.5));
})";
    project.image.channels[0].cubeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    int i = int(p.x);
    vec3 d = i==0 ? vec3(1,-0.5,0.5) : i==1 ? vec3(-1,-0.5,-0.5) :
             i==2 ? vec3(-0.5,1,-0.5) : i==3 ? vec3(-0.5,-1,0.5) :
             i==4 ? vec3(-0.5,-0.5,1) : vec3(0.5,-0.5,-1);
    c = texture(iChannel0, d);
    c.a += abs(iChannelResolution[0].x-1024.0) + abs(iChannelResolution[0].y-1024.0) +
           abs(iChannelResolution[0].z-1.0);
})";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(6, 1, {}));
    std::array<unsigned char, 24> values{};
    glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, values.data());
    constexpr std::array<std::array<int, 3>, 6> expected{{
        {{232, 75, 180}}, {{23, 75, 75}}, {{75, 232, 75}},
        {{75, 23, 180}}, {{75, 75, 232}}, {{180, 75, 23}}
    }};
    for (int i = 0; i < 6; ++i)
    {
        for (int component = 0; component < 3; ++component)
            EXPECT_NEAR(values[i * 4 + component], expected[i][component], 1) << i << ":" << component;
        EXPECT_EQ(values[i * 4 + 3], 0);
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST(ShaderDiagnosticTest, WrapperBoundaryErrorUsesApproximateCubeLocation)
{
    const std::string log = "3(1) : warning C7022: unrecognized profile specifier\n"
                            "3(1) : error C0502: syntax error at token invalid\n"
                            "1(2) : error C0000: common error\n"
                            "2(1) : error C0000: cube error\n";
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    Ftoy::Render::appendShaderDiagnostics(log, Ftoy::Render::ShaderSource::CubeA, "first\nsecond", "first\ninvalid syntax\n",
        diagnostics);
    ASSERT_EQ(diagnostics.size(), 3u);
    EXPECT_EQ(diagnostics[0].source, Ftoy::Render::ShaderSource::CubeA);
    EXPECT_EQ(diagnostics[0].line, 2u);
    EXPECT_NE(diagnostics[0].message.find("approximate location"), std::string::npos);
    EXPECT_NE(diagnostics[0].message.find("syntax error at token invalid"), std::string::npos);
    EXPECT_EQ(diagnostics[1].source, Ftoy::Render::ShaderSource::Common);
    EXPECT_EQ(diagnostics[1].line, 2u);
    EXPECT_EQ(diagnostics[2].source, Ftoy::Render::ShaderSource::CubeA);
    EXPECT_EQ(diagnostics[2].line, 1u);
}

TEST_F(ImageRendererTest, CubeFeedbackPreservesHistoryAndTransactionalCompiles)
{
    ImageRenderer renderer;
    std::string error;
    ImageProject project;
    project.cubeA.emplace();
    project.cubeA->channels[0].cubeA = true;
    project.cubeA->channels[0].filter = ImageChannel::Filter::Mipmap;
    project.cubeA->channels[0].anisotropy = 16;
    project.cubeA->source = R"(
void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) {
    c = vec4(textureLod(iChannel0, -d, 2.0).r + 0.125, 0, 0, 1);
})";
    project.image.channels[0].cubeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Mipmap;
    project.image.channels[0].anisotropy = 8;
    project.image.source = "void mainImage(out vec4 c,in vec2 p){c=textureLod(iChannel0,vec3(1,0,0),2.0);}";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 32, 1);
    EXPECT_NEAR(pixel(renderer)[0], 64, 1);
    ASSERT_FALSE(renderer.render(1, 1, {}, false));
    glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
    std::array<unsigned char, 4> paused{};
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, paused.data());
    EXPECT_NEAR(paused[0], 64, 1);
    ASSERT_TRUE(renderer.render(2, 1, {}));
    glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
    std::array<unsigned char, 8> resized{};
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, resized.data());
    EXPECT_NEAR(resized[0], 96, 1);
    project.cubeA->source += "\ninvalid syntax";
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    EXPECT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    EXPECT_EQ(diagnostics[0].source, Ftoy::Render::ShaderSource::CubeA);
    EXPECT_NEAR(pixel(renderer)[0], 128, 1);
    renderer.restart();
    ASSERT_TRUE(renderer.render(3, 1, {}));
    glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
    std::array<unsigned char, 12> restarted{};
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, restarted.data());
    EXPECT_NEAR(restarted[0], 32, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CubeFeedbackReadsOppositeFaceFromOneCompletePreviousCube)
{
    ImageProject project;
    project.cubeA.emplace();
    project.cubeA->channels[0].cubeA = true;
    project.cubeA->channels[0].filter = ImageChannel::Filter::Nearest;
    project.cubeA->source = R"(
void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) {
    if (iFrame == 0)
        c = vec4(d.x > 0.0 ? 0.125 : 0.375, 0, 0, 1);
    else
        c = texture(iChannel0, -d);
})";
    project.image.channels[0].cubeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = texture(iChannel0, p.x < 1.0 ? vec3(1,0,0) : vec3(-1,0,0));
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    std::array<unsigned char, 8> pixels{};
    ImageFrame frame;
    for (int iteration = 0; iteration < 3; ++iteration)
    {
        frame.frame = iteration;
        ASSERT_TRUE(renderer.render(2, 1, frame));
        glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const bool swapped = iteration == 1;
        EXPECT_NEAR(pixels[0], swapped ? 96 : 32, 1) << iteration;
        EXPECT_NEAR(pixels[4], swapped ? 32 : 96, 1) << iteration;
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CubePassSharesFrameSnapshotWithBufferAndImage)
{
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = vec4(iTime, iTimeDelta, iFrameRate / 100.0, float(iFrame) / 100.0);
})";
    project.cubeA.emplace();
    project.cubeA->channels[0].buffer = 0;
    project.cubeA->source = R"(
void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) {
    vec4 here = vec4(iTime, iTimeDelta, iFrameRate / 100.0, float(iFrame) / 100.0);
    c = abs(texture(iChannel0, vec2(0.5)) - here);
})";
    project.image.channels[0].cubeA = true;
    project.image.channels[1].buffer = 0;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    vec4 here = vec4(iTime, iTimeDelta, iFrameRate / 100.0, float(iFrame) / 100.0);
    c = texture(iChannel0, vec3(1,0,0)) + abs(texture(iChannel1, vec2(0.5)) - here);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    frame.time = 0.25f;
    frame.delta = 0.125f;
    frame.rate = 50.0f;
    frame.frame = 25;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    std::array<unsigned char, 4> pixels{};
    glBindTexture(GL_TEXTURE_2D, renderer.getTexture());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    for (const auto value : pixels)
        EXPECT_EQ(value, 0);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CubePassOrderRecompileAndReactivation)
{
    ImageProject project;
    for (int i = 0; i < 4; ++i)
    {
        project.buffers[i].emplace();
        auto& pass = *project.buffers[i];
        pass.source = "void mainImage(out vec4 c,in vec2 p){c=vec4(texture(iChannel0,vec2(0.5)).r+0.0625,0,0,1);}";
        if (i > 0)
            pass.channels[0].buffer = i - 1;
        else
        {
            pass.channels[0].cubeA = true;
            pass.source = "void mainImage(out vec4 c,in vec2 p)"
                          "{c=vec4(texture(iChannel0,vec3(1,0,0)).r+0.0625,0,0,1);}";
        }
    }
    project.cubeA.emplace();
    project.cubeA->channels[0].buffer = 3;
    project.cubeA->source = "void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d)"
                            "{c=vec4(texture(iChannel0,vec2(0.5)).r+0.0625,0,0,1);}";
    project.image.channels[0].cubeA = true;
    project.image.source = "void mainImage(out vec4 c,in vec2 p){c=texture(iChannel0,vec3(1,0,0));}";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 80, 1);
    EXPECT_FALSE(renderer.render(0, 1, {}));
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 159, 1);
    project.common = "invalid syntax";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NEAR(pixel(renderer)[0], 239, 1);
    project.common.clear();
    project.cubeA.reset();
    project.buffers[0]->channels[0].cubeA = false;
    project.buffers[0]->source = "void mainImage(out vec4 c,in vec2 p){c=vec4(0);}";
    project.image.channels[0].cubeA = false;
    project.image.source = "void mainImage(out vec4 c,in vec2 p){c=vec4(0,1,0,1);}";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer)[1], 255);
    project.cubeA.emplace();
    project.cubeA->channels[0].cubeA = true;
    project.cubeA->source = "void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d)"
                            "{c=vec4(texture(iChannel0,d).r+0.125,0,0,1);}";
    project.image.channels[0].cubeA = true;
    project.image.source = "void mainImage(out vec4 c,in vec2 p){c=texture(iChannel0,vec3(1,0,0));}";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 32, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CubeBindingsHaveIndependentSamplerState)
{
    ImageProject project;
    project.cubeA.emplace();
    project.cubeA->source = "void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d){c=vec4(1);}";
    for (int i = 0; i < 2; ++i)
    {
        project.image.channels[i].cubeA = true;
        project.image.channels[i].repeat = true;
    }
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.channels[1].filter = ImageChannel::Filter::Mipmap;
    project.image.channels[1].anisotropy = 64; // Exercise hardware clamping even when the limit is 16.
    auto& staticCube = project.image.channels[2];
    staticCube.kind = Ftoy::Render::StaticMediaKind::Cubemap;
    staticCube.width = staticCube.height = 1;
    for (auto& face : staticCube.pixels)
        face = {0, 0, 255, 255};
    project.image.source = "void mainImage(out vec4 c,in vec2 p)"
                           "{c=texture(iChannel0,vec3(1,0,0))+texture(iChannel1,vec3(1,0,0))"
                           "+texture(iChannel2,vec3(1,0,0));}";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    std::array<GLint, 2> samplers{};
    for (GLuint i = 0; i < 2; ++i)
    {
        glGetIntegeri_v(GL_SAMPLER_BINDING, i, &samplers[i]);
        ASSERT_NE(samplers[i], 0);
        GLint wrap = 0, filter = 0;
        for (const auto axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
        {
            glGetSamplerParameteriv(samplers[i], axis, &wrap);
            EXPECT_EQ(wrap, GL_CLAMP_TO_EDGE);
        }
        glGetSamplerParameteriv(samplers[i], GL_TEXTURE_MIN_FILTER, &filter);
        EXPECT_EQ(filter, i == 0 ? GL_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
    }
    EXPECT_NE(samplers[0], samplers[1]);
    if (GLEW_VERSION_4_6 || GLEW_ARB_texture_filter_anisotropic || GLEW_EXT_texture_filter_anisotropic)
    {
        GLfloat maximum = 0, value = 0;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maximum);
        glGetSamplerParameterfv(samplers[0], GL_TEXTURE_MAX_ANISOTROPY, &value);
        EXPECT_FLOAT_EQ(value, 1.0f);
        glGetSamplerParameterfv(samplers[1], GL_TEXTURE_MAX_ANISOTROPY, &value);
        EXPECT_FLOAT_EQ(value, std::min(maximum, 64.0f));
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, AnisotropyUsesIndependentBindingSamplers)
{
    if (!GLEW_VERSION_4_6 && !GLEW_ARB_texture_filter_anisotropic && !GLEW_EXT_texture_filter_anisotropic)
        GTEST_SKIP() << "Anisotropic filtering is unavailable";
    GLfloat maximum = 0;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maximum);
    ASSERT_GE(maximum, 1.0f);
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }";
    project.image.channels[0].buffer = 0;
    project.image.channels[1].buffer = 0;
    project.image.channels[0].anisotropy = 1;
    project.image.channels[1].anisotropy = 64; // Exercise clamping even when the device supports 16.
    project.image.channels[1].filter = ImageChannel::Filter::Nearest;
    project.image.channels[2].keyboard = true;
    project.image.channels[2].anisotropy = 16;
    project.image.channels[3].anisotropy = 16;
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    std::array<GLint, 4> samplers{};
    for (GLuint i = 0; i < samplers.size(); ++i)
        glGetIntegeri_v(GL_SAMPLER_BINDING, i, &samplers[i]);
    ASSERT_NE(samplers[0], samplers[1]);
    for (int i = 0; i < 4; ++i)
    {
        ASSERT_NE(samplers[i], 0);
        GLfloat value = 0;
        glGetSamplerParameterfv(static_cast<GLuint>(samplers[i]), GL_TEXTURE_MAX_ANISOTROPY, &value);
        EXPECT_FLOAT_EQ(value, i == 1 ? std::min(64.0f, maximum) : 1.0f);
    }
    GLint filter = 0;
    glGetSamplerParameteriv(static_cast<GLuint>(samplers[1]), GL_TEXTURE_MIN_FILTER, &filter);
    EXPECT_EQ(filter, GL_NEAREST);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, CubePassRejectsMissingProducerAndRetainsPreview)
{
    ImageRenderer renderer;
    std::string error;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, in vec2 p){ c=vec4(1,0,0,1); }";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    project.image.channels[0].cubeA = true;
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Cube A"), std::string::npos);
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

TEST_F(ImageRendererTest, CubePassRendersDirectionAndFeedback)
{
    ImageRenderer renderer;
    std::string error;
    ImageProject project;
    project.cubeA.emplace();
    project.cubeA->channels[0].cubeA = true;
    project.cubeA->source = R"(
void mainCubemap(out vec4 c, in vec2 p, in vec3 origin, in vec3 direction) {
    c = vec4(0.5 + 0.25 * direction, texture(iChannel0, direction).a + 0.25);
})";
    project.image.channels[0].cubeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = texture(iChannel0, vec3(1, 0, 0));
})";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto first = pixel(renderer);
    EXPECT_NEAR(first[0], 191, 1);
    EXPECT_NEAR(first[1], 127, 1);
    EXPECT_NEAR(first[2], 127, 1);
    EXPECT_NEAR(first[3], 64, 1);
    const auto second = pixel(renderer);
    EXPECT_NEAR(second[3], 128, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, AnisotropyAppliesToStaticMedia)
{
    if (!GLEW_VERSION_4_6 && !GLEW_ARB_texture_filter_anisotropic && !GLEW_EXT_texture_filter_anisotropic)
        GTEST_SKIP() << "Anisotropic filtering is unavailable";
    GLfloat maximum = 0;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maximum);
    std::array<ImageChannel, 4> channels{};
    for (int i = 0; i < 3; ++i)
    {
        channels[i].width = channels[i].height = 1;
        channels[i].anisotropy = 8;
        channels[i].pixels[0] = {255, 0, 0, 255};
    }
    channels[1].kind = Ftoy::Render::StaticMediaKind::Volume;
    channels[2].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    for (auto& face : channels[2].pixels)
        face = {255, 0, 0, 255};
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(1); }", channels, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    for (GLuint i = 0; i < 3; ++i)
    {
        GLint sampler = 0;
        glGetIntegeri_v(GL_SAMPLER_BINDING, i, &sampler);
        ASSERT_NE(sampler, 0);
        GLfloat value = 0;
        glGetSamplerParameterfv(static_cast<GLuint>(sampler), GL_TEXTURE_MAX_ANISOTROPY, &value);
        EXPECT_FLOAT_EQ(value, std::min(8.0f, maximum));
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, UnsupportedAnisotropyKeepsOrdinaryFiltering)
{
    // Exercise capability detection even when the test driver exposes the extension.
    struct RestoreCapabilities
    {
        GLboolean version = GLEW_VERSION_4_6;
        GLboolean arb = GLEW_ARB_texture_filter_anisotropic;
        GLboolean ext = GLEW_EXT_texture_filter_anisotropic;
        ~RestoreCapabilities()
        {
            __GLEW_VERSION_4_6 = version;
            __GLEW_ARB_texture_filter_anisotropic = arb;
            __GLEW_EXT_texture_filter_anisotropic = ext;
        }
    } restore;
    __GLEW_VERSION_4_6 = GL_FALSE;
    __GLEW_ARB_texture_filter_anisotropic = GL_FALSE;
    __GLEW_EXT_texture_filter_anisotropic = GL_FALSE;
    std::array<ImageChannel, 4> channels{};
    channels[0].width = channels[0].height = 1;
    channels[0].pixels[0] = {255, 0, 0, 255};
    channels[0].anisotropy = 16;
    channels[0].filter = ImageChannel::Filter::Linear;
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5)); }",
        channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    GLint sampler = 0, filter = 0;
    glGetIntegeri_v(GL_SAMPLER_BINDING, 0, &sampler);
    ASSERT_NE(sampler, 0);
    glGetSamplerParameteriv(static_cast<GLuint>(sampler), GL_TEXTURE_MIN_FILTER, &filter);
    EXPECT_EQ(filter, GL_LINEAR);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST(ChannelAssetsTest, BundledFilesDecode)
{
    const auto assets = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    bool foundTexture = false;
    bool foundCube = false;
    int videoCount = 0;
    for (const auto& asset : assets)
    {
        SCOPED_TRACE(asset.path.string());
        if (asset.isVideo)
        {
            ++videoCount;
            EXPECT_TRUE(std::filesystem::is_regular_file(asset.previewPath));
            continue; // CPU decoder and preview pixels are covered by ChannelAssets tests.
        }
        const auto channel = Ftoy::Assets::decodeChannel(asset, true);
        EXPECT_GT(channel.width, 0);
        EXPECT_GT(channel.height, 0);
        if (asset.kind == Ftoy::Render::StaticMediaKind::Cubemap)
        {
            foundCube = true;
            for (const auto& face : channel.pixels)
                EXPECT_EQ(face.size(), static_cast<std::size_t>(channel.width) * channel.height * channel.format.channels *
                    (channel.format.componentType == Ftoy::Render::PixelFormat::ComponentType::UInt16 ? 2 : 1));
        }
        else
        {
            foundTexture = true;
        }
    }
    EXPECT_TRUE(foundTexture);
    EXPECT_TRUE(foundCube);
    EXPECT_EQ(videoCount, 4);
}

TEST_F(ImageRendererTest, RejectsCustomSamplerAndUniformBlock)
{
    ImageRenderer renderer;
    std::string error;
    EXPECT_FALSE(renderer.compile(R"(
uniform highp sampler2DArray iChannelOther;
void mainImage(out vec4 color, in vec2 p) {
    color = texture(iChannelOther, vec3(p, 0));
}
)",
                                  {},
                                  error));
    EXPECT_NE(error.find("Unsupported sampler"), std::string::npos) << error;
    EXPECT_FALSE(renderer.compile(R"(
uniform Params { vec4 color; };
void mainImage(out vec4 outputColor, in vec2 p) {
    outputColor = color;
}
)",
                                  {},
                                  error));
    EXPECT_NE(error.find("Uniform blocks"), std::string::npos) << error;
    EXPECT_EQ(renderer.getTexture(), 0u);
}

TEST_F(ImageRendererTest, FiltersAreIndependentPerChannel)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    channels[0].width = 2;
    channels[0].height = 1;
    channels[0].pixels[0] = {0, 0, 0, 255, 200, 0, 0, 255};
    channels[0].filter = ImageChannel::Filter::Nearest;
    channels[1] = channels[0];
    channels[1].filter = ImageChannel::Filter::Linear;
    std::string error;
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) {
    vec2 uv = vec2(0.375, 0.5);
    color = vec4(texture(iChannel0, uv).r, texture(iChannel1, uv).r,
                 iChannelResolution[1].x == 2.0 ? 1.0 : 0.0, 1.0);
}
)",
                                 channels,
                                 error))
        << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 50, 255, 255}));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, KeyboardSnapshotIsSharedAcrossPassesAndSurvivesFailedCompile)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->channels[0].keyboard = true;
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texelFetch(iChannel0, ivec2(65, 0), 0).r,
                 texelFetch(iChannel0, ivec2(65, 1), 0).r,
                 texelFetch(iChannel0, ivec2(65, 2), 0).r, 1.0);
})";
    project.image.channels[0].keyboard = true;
    project.image.channels[1].buffer = 0;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    vec3 keys = vec3(texelFetch(iChannel0, ivec2(65, 0), 0).r,
                     texelFetch(iChannel0, ivec2(65, 1), 0).r,
                     texelFetch(iChannel0, ivec2(65, 2), 0).r);
    vec3 difference = abs(keys - texelFetch(iChannel1, ivec2(0), 0).rgb);
    color = vec4(difference, iChannelResolution[0].xy == vec2(256, 3) ? 1.0 : 0.0);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    for (int state = 0; state < 3; ++state)
    {
        frame.keyboard[65] = state == 2 ? 0 : 255;
        frame.keyboard[Ftoy::Render::KeyboardWidth + 65] = state == 0 ? 255 : 0;
        frame.keyboard[2 * Ftoy::Render::KeyboardWidth + 65] = 255;
        ASSERT_TRUE(renderer.render(1, 1, frame));
        const auto buffer = texturePixel(renderer.getBufferTexture(0));
        EXPECT_FLOAT_EQ(buffer[0], state == 2 ? 0.0f : 1.0f);
        EXPECT_FLOAT_EQ(buffer[1], state == 0 ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(buffer[2], 1.0f);
        const auto image = texturePixel(renderer.getTexture());
        EXPECT_NEAR(image[0], 0.0f, 1.0f / 255.0f);
        EXPECT_NEAR(image[1], 0.0f, 1.0f / 255.0f);
        EXPECT_NEAR(image[2], 0.0f, 1.0f / 255.0f);
        EXPECT_NEAR(image[3], 1.0f, 1.0f / 255.0f);
    }
    project.image.source = "invalid shader";
    EXPECT_FALSE(renderer.compile(project, error));
    ASSERT_TRUE(renderer.render(1, 1, frame));
    EXPECT_NEAR(texturePixel(renderer.getTexture())[3], 1.0f, 1.0f / 255.0f);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, SourceOnlyCompilePublishesNewPixelAndRetainsLastSuccess)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(1, 0, 0, 1); }", channels, error));
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(0, 1, 0, 1); }", channels, error));
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 255, 0, 255}));
    EXPECT_FALSE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { broken }", channels, error));
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 255, 0, 255}));
}

TEST_F(ImageRendererTest, VolumeTexelsAndResolution)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    auto& volume = channels[0];
    volume.kind = Ftoy::Render::StaticMediaKind::Volume;
    volume.width = 3;
    volume.height = 2;
    volume.depth = 2;
    volume.format.channels = 1;
    volume.pixels[0] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    std::string error;
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) {
    vec4 v = texelFetch(iChannel0, ivec3(1, 1, 1), 0);
    color = vec4(v.r, v.g, iChannelResolution[0] == vec3(3, 2, 2) ? v.a : 0.0, 1.0);
})", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{11, 0, 255, 255}));
}

TEST_F(ImageRendererTest, VolumeSamplerStateAndUnpackState)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    auto& volume = channels[0];
    volume.kind = Ftoy::Render::StaticMediaKind::Volume;
    volume.width = 3;
    volume.height = 1;
    volume.depth = 2;
    volume.format.channels = 4;
    volume.pixels[0] = {0, 0, 0, 40, 0, 0, 0, 40, 0, 0, 0, 40,
                        200, 0, 0, 120, 200, 0, 0, 120, 200, 0, 0, 120};
    volume.filter = ImageChannel::Filter::Nearest;
    channels[1] = volume;
    channels[1].filter = ImageChannel::Filter::Linear;
    channels[1].repeat = false;
    channels[2] = volume;
    channels[2].filter = ImageChannel::Filter::Mipmap;
    GLuint unpackBuffer = 0;
    glGenBuffers(1, &unpackBuffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 4, nullptr, GL_STATIC_DRAW);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 5);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 2);
    std::string error;
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel0, vec3(0.5, 0.5, 1.25)).r,
                 texture(iChannel1, vec3(0.5, 0.5, 0.5)).r,
                 textureLod(iChannel2, vec3(0.5), 1.0).r,
                 texture(iChannel0, vec3(0.5, 0.5, 0.75)).a);
})", channels, error)) << error;
    GLint state = 0;
    glGetIntegerv(GL_UNPACK_IMAGE_HEIGHT, &state); EXPECT_EQ(state, 5);
    glGetIntegerv(GL_UNPACK_SKIP_IMAGES, &state); EXPECT_EQ(state, 2);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &state); EXPECT_EQ(state, unpackBuffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &unpackBuffer);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    const auto result = pixel(renderer);
    EXPECT_EQ(result[0], 0);
    EXPECT_NEAR(result[1], 100, 1);
    EXPECT_NEAR(result[2], 100, 1);
    // Output alpha is forced opaque for presentation; verify source alpha via RGB below.
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texture(iChannel0, vec3(0.5, 0.5, 0.75)).a,
                 texture(iChannel1, vec3(0.5, 0.5, 1.25)).r, 0, 1);
})", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{120, 200, 0, 255}));
}

TEST_F(ImageRendererTest, MixedVolumeAndFailedVolumeEditsRetainProgram)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    channels[0].kind = Ftoy::Render::StaticMediaKind::Volume;
    channels[0].width = 3;
    channels[0].height = 1;
    channels[0].depth = 2;
    channels[0].format.channels = 1;
    channels[0].pixels[0] = {1, 2, 3, 4, 5, 6};
    channels[1].width = channels[1].height = 1;
    channels[1].pixels[0] = {20, 0, 0, 255};
    channels[2].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    channels[2].width = channels[2].height = 1;
    for (auto& face : channels[2].pixels)
        face = {30, 0, 0, 255};
    const std::string shader = R"(
void mainImage(out vec4 color, in vec2 p) {
    color = vec4(texelFetch(iChannel0, ivec3(2, 0, 1), 0).r,
                 texture(iChannel1, vec2(0.5)).r, texture(iChannel2, vec3(1, 0, 0)).r, 1);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(shader, channels, error)) << error;
    const auto expected = std::array<unsigned char, 4>{6, 20, 30, 255};
    EXPECT_EQ(pixel(renderer), expected);
    channels[0].pixels[0].pop_back();
    EXPECT_FALSE(renderer.compile(shader, channels, error));
    EXPECT_EQ(pixel(renderer), expected);
    channels[0].pixels[0].push_back(6);
    channels[0].kind = Ftoy::Render::StaticMediaKind::Texture2D;
    channels[0].pixels[0].resize(3);
    EXPECT_FALSE(renderer.compile(shader, channels, error));
    EXPECT_EQ(pixel(renderer), expected);
    channels[0].kind = Ftoy::Render::StaticMediaKind::Volume;
    channels[0].pixels[0] = {1, 2, 3, 4, 5, 6};
    channels[0].depth = 0;
    EXPECT_FALSE(renderer.compile(shader, channels, error));
    EXPECT_EQ(pixel(renderer), expected);
    channels[0].depth = 2;
    channels[0].format.channels = 2;
    EXPECT_FALSE(renderer.compile(shader, channels, error));
    EXPECT_EQ(pixel(renderer), expected);
    channels[0].format.channels = 1;
    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &maxSize);
    for (int axis = 0; axis < 3; ++axis)
    {
        channels[0].width = channels[0].height = channels[0].depth = 1;
        if (axis == 0)
            channels[0].width = maxSize + 1;
        else if (axis == 1)
            channels[0].height = maxSize + 1;
        else
            channels[0].depth = maxSize + 1;
        channels[0].pixels[0].resize(static_cast<std::size_t>(maxSize) + 1);
        EXPECT_FALSE(renderer.compile(shader, channels, error));
        EXPECT_NE(error.find("exceeds device limits"), std::string::npos);
        EXPECT_EQ(pixel(renderer), expected);
    }
}

TEST_F(ImageRendererTest, VolumeRgbaThroughBuffer)
{
    ImageRenderer renderer;
    ImageProject project;
    project.buffers[0].emplace();
    auto& volume = project.buffers[0]->channels[0];
    volume.kind = Ftoy::Render::StaticMediaKind::Volume;
    volume.width = 3;
    volume.height = 2;
    volume.depth = 2;
    volume.pixels[0].resize(3 * 2 * 2 * 4);
    const std::size_t offset = ((1 * 2 + 1) * 3 + 2) * 4;
    volume.pixels[0][offset] = 17;
    volume.pixels[0][offset + 1] = 83;
    volume.pixels[0][offset + 2] = 169;
    volume.pixels[0][offset + 3] = 231;
    project.buffers[0]->source = R"(
void mainImage(out vec4 color, in vec2 p) { color = texelFetch(iChannel0, ivec3(2, 1, 1), 0); }
)";
    project.image.channels[0].buffer = 0;
    project.image.source = R"(
void mainImage(out vec4 color, in vec2 p) {
    vec4 value = texelFetch(iChannel0, ivec2(0), 0);
    color = vec4(value.rgb, 1);
}
)";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{17, 83, 169, 255}));
    const auto bufferPixel = texturePixel(renderer.getBufferTexture(0));
    EXPECT_NEAR(bufferPixel[3], 231.0f / 255.0f, 0.001f);
}

TEST_F(ImageRendererTest, BundledVolumesSampleOriginalVoxelBytes)
{
    const auto catalog = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    struct Fixture
    {
        const char* name;
        std::array<unsigned char, 4> expected;
    };
    const std::array<Fixture, 2> fixtures = {{
        {"Grey Noise3D", {80, 0, 0, 255}},
        {"RGBA Noise3D", {101, 236, 44, 212}}
    }};
    for (const auto& fixture : fixtures)
    {
        SCOPED_TRACE(fixture.name);
        const auto asset = std::ranges::find_if(catalog, [&](const auto& value)
        {
            return value.name == fixture.name && value.kind == Ftoy::Render::StaticMediaKind::Volume;
        });
        ASSERT_NE(asset, catalog.end());
        std::array<ImageChannel, 4> channels{};
        channels[0] = Ftoy::Assets::decodeChannel(*asset, false);
        ImageRenderer renderer;
        std::string error;
        ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) {
    color = texelFetch(iChannel0, ivec3(1, 2, 3), 0);
})", channels, error)) << error;
        EXPECT_EQ(pixel(renderer), fixture.expected);
    }
}

TEST_F(ImageRendererTest, SwitchingChannelTypesPublishesEachBinding)
{
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    const std::string source2D = R"(
void mainImage(out vec4 color, in vec2 p) { color = texelFetch(iChannel0, ivec2(0), 0); }
)";
    ASSERT_TRUE(renderer.compile(source2D, channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 0, 0, 255}));
    channels[0].width = channels[0].height = 1;
    channels[0].pixels[0] = {11, 22, 33, 255};
    ASSERT_TRUE(renderer.compile(source2D, channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{11, 22, 33, 255}));
    channels[0].kind = Ftoy::Render::StaticMediaKind::Cubemap;
    for (auto& face : channels[0].pixels)
        face = {44, 55, 66, 255};
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) { color = texture(iChannel0, vec3(1, 0, 0)); }
)", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{44, 55, 66, 255}));
    channels[0].kind = Ftoy::Render::StaticMediaKind::Volume;
    channels[0].pixels[0] = {77, 88, 99, 255};
    ASSERT_TRUE(renderer.compile(R"(
void mainImage(out vec4 color, in vec2 p) { color = texelFetch(iChannel0, ivec3(0), 0); }
)", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{77, 88, 99, 255}));
}

static bool awaitSound(ImageRenderer& renderer, Ftoy::Render::SoundBlock& block, std::string& error)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (renderer.pollSound(block, error))
            return true;
        if (!error.empty())
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    error = "Timed out waiting for Sound readback";
    return false;
}

TEST_F(ImageRendererTest, SoundPcmUsesAbsoluteSamplesAndFrameInputs)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iSampleRate / 44100.0); }";
    project.buffers[0].emplace().source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0.25); }";
    project.common = "float commonValue() { return 0.125; }";
    project.sound.emplace().source = R"(
vec2 mainSound(int samp, float time) {
    float keys = texelFetch(iChannel1, ivec2(65, 0), 0).r;
    return vec2(float(samp) / 10000.0 + commonValue(), time + texture(iChannel0, vec2(0.5)).r + keys * iMouse.x);
})";
    project.sound->channels[0].buffer = 0;
    project.sound->channels[1].keyboard = true;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    frame.keyboard[65] = 255;
    frame.mouse[0] = 0.125f;
    ASSERT_TRUE(renderer.render(2, 2, frame));
    EXPECT_NEAR(texturePixel(renderer.getTexture(), 2, 2)[0], 1.0f, 0.001f);
    ASSERT_TRUE(renderer.submitSound(37, frame, error)) << error;
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_EQ(block.firstSample, 37u);
    EXPECT_EQ(block.frameCount, Ftoy::Audio::framesPerBlock);
    for (const auto i : {0, 255, 256, 1023})
    {
        EXPECT_NEAR(block.samples[i * 2], static_cast<float>(37 + i) / 10000.0f + 0.125f, 0.0001f);
        EXPECT_NEAR(block.samples[i * 2 + 1], static_cast<float>(37 + i) / 44100.0f + 0.375f, 0.0001f);
    }
}

TEST_F(ImageRendererTest, SoundReadbackRetiresInOrderAndInvalidatesReset)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source =
        "vec2 mainSound(int samp, float time) { return vec2(float(samp) / 10000.0, 2.0); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    for (int i = 0; i < Ftoy::Audio::readbackSlotCount; ++i)
        ASSERT_TRUE(renderer.submitSound(19 + i * Ftoy::Audio::framesPerBlock, {}, error)) << error;
    EXPECT_FALSE(renderer.submitSound(9999, {}, error));
    auto replacement = project;
    replacement.sound->source = "vec2 mainSound(int samp, float time) { return vec2(-0.25); }";
    ASSERT_TRUE(renderer.compile(replacement, error)) << error;
    replacement.sound->source = "vec2 mainSound(int samp, float time) { return invalid; }";
    EXPECT_FALSE(renderer.compile(replacement, error));
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_EQ(block.firstSample, 19u);
    EXPECT_FLOAT_EQ(block.samples[1], 1.0f);
    ASSERT_TRUE(renderer.submitSound(9000, {}, error)) << error;
    for (int i = 1; i < Ftoy::Audio::readbackSlotCount; ++i)
    {
        ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
        EXPECT_EQ(block.firstSample, 19u + i * Ftoy::Audio::framesPerBlock);
    }
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_EQ(block.firstSample, 9000u);
    ASSERT_TRUE(renderer.submitSound(0, {}, error)) << error;
    renderer.resetSound();
    ASSERT_TRUE(renderer.submitSound(1, {}, error)) << error;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_EQ(block.firstSample, 1u);
    EXPECT_EQ(block.generation, 1u);
    EXPECT_FALSE(renderer.submitSound(static_cast<std::uint64_t>(std::numeric_limits<int>::max()), {}, error));
    EXPECT_FALSE(error.empty());
}

TEST_F(ImageRendererTest, SoundCompileFailureRetainsProgramAndDiagnostics)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.25, -0.5); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    project.sound->source = "vec2 mainSound(int samp, float time) { return missing_symbol; }";
    std::vector<Ftoy::Render::ShaderDiagnostic> diagnostics;
    EXPECT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty());
    EXPECT_EQ(diagnostics[0].source, Ftoy::Render::ShaderSource::Sound);
    ASSERT_TRUE(renderer.submitSound(0, {}, error)) << error;
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_FLOAT_EQ(block.samples[0], 0.25f);
    EXPECT_FLOAT_EQ(block.samples[1], -0.5f);
    project.sound->source = "vec2 mainSound(int samp, float time) { return vec2(commonValue()); }";
    project.common = "float commonValue() { return missing_common; }";
    diagnostics.clear();
    EXPECT_FALSE(renderer.compile(project, error, &diagnostics));
    EXPECT_TRUE(std::ranges::any_of(diagnostics, [](const auto& diagnostic)
        { return diagnostic.source == Ftoy::Render::ShaderSource::Common; }));
}

TEST_F(ImageRendererTest, SoundSanitizesNonfiniteAndRestoresPixelPackState)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source = R"(
vec2 mainSound(int samp, float time) {
    return samp % 2 == 0 ? vec2(uintBitsToFloat(0x7fc00000u), uintBitsToFloat(0x7f800000u)) : vec2(5.0, -5.0);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    GLuint buffer = 0, read = 0, draw = 0;
    glGenBuffers(1, &buffer);
    glGenFramebuffers(1, &read);
    glGenFramebuffers(1, &draw);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glViewport(2, 3, 7, 9);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 600);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 3);
    glPixelStorei(GL_PACK_SKIP_ROWS, 2);
    glPixelStorei(GL_PACK_SWAP_BYTES, GL_TRUE);
    ASSERT_TRUE(renderer.submitSound(0, {}, error)) << error;
    for (const auto [name, expected] : std::array<std::pair<GLenum, GLint>, 8> {{
        {GL_READ_FRAMEBUFFER_BINDING, static_cast<GLint>(read)},
        {GL_DRAW_FRAMEBUFFER_BINDING, static_cast<GLint>(draw)},
        {GL_PIXEL_PACK_BUFFER_BINDING, static_cast<GLint>(buffer)}, {GL_PACK_ALIGNMENT, 8},
        {GL_PACK_ROW_LENGTH, 600}, {GL_PACK_SKIP_PIXELS, 3}, {GL_PACK_SKIP_ROWS, 2}, {GL_PACK_SWAP_BYTES, 1}}})
    {
        GLint value = 0;
        glGetIntegerv(name, &value);
        EXPECT_EQ(value, expected);
    }
    GLint viewport[4] {};
    glGetIntegerv(GL_VIEWPORT, viewport);
    EXPECT_EQ((std::array<int, 4>{viewport[0], viewport[1], viewport[2], viewport[3]}),
        (std::array<int, 4>{2, 3, 7, 9}));
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_FLOAT_EQ(block.samples[0], 0.0f);
    EXPECT_FLOAT_EQ(block.samples[1], 0.0f);
    EXPECT_FLOAT_EQ(block.samples[2], 1.0f);
    EXPECT_FLOAT_EQ(block.samples[3], -1.0f);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteBuffers(1, &buffer);
    glDeleteFramebuffers(1, &read);
    glDeleteFramebuffers(1, &draw);
}

TEST_F(ImageRendererTest, SoundSamplesCurrentGeneratedCubeAndTargetResolution)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.cubeA.emplace().source = R"(
void mainCubemap(out vec4 c, vec2 p, vec3 origin, vec3 direction) { c = vec4(0.375, 0, 0, 1); }
)";
    project.sound.emplace().source = R"(
vec2 mainSound(int samp, float time) {
    return vec2(texture(iChannel0, vec3(1, 0, 0)).r, iResolution.x / 512.0 + iResolution.y / 8.0);
})";
    project.sound->channels[0].cubeA = true;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(2, 2, {}));
    ASSERT_TRUE(renderer.submitSound(0, {}, error)) << error;
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_NEAR(block.samples[0], 0.375f, 0.001f);
    EXPECT_FLOAT_EQ(block.samples[1], 1.0f);
}

TEST_F(ImageRendererTest, SoundReadbackErrorDoesNotReuseUnfencedSlot)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.25); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    glBindBuffer(GL_TEXTURE_2D, 0); // Leave a GL error before a transfer that can still be queued.
    EXPECT_FALSE(renderer.submitSound(0, {}, error));
    EXPECT_FALSE(error.empty());
    for (int i = 0; i < Ftoy::Audio::readbackSlotCount - 1; ++i)
        ASSERT_TRUE(renderer.submitSound(Ftoy::Audio::framesPerBlock * (i + 1), {}, error)) << error;
    EXPECT_FALSE(renderer.submitSound(6000, {}, error));
    Ftoy::Render::SoundBlock block;
    for (int i = 0; i < Ftoy::Audio::readbackSlotCount - 1; ++i)
    {
        ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
        EXPECT_EQ(block.firstSample, static_cast<std::uint64_t>(Ftoy::Audio::framesPerBlock * (i + 1)));
    }
}

TEST_F(ImageRendererTest, SoundPlaybackUsesGeneratedFramesAndRecoversFromUnderrun)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.cubeA.emplace().source =
        "void mainCubemap(out vec4 c, vec2 p, vec3 o, vec3 d) { c = vec4(0.25); }";
    project.sound.emplace().source =
        "vec2 mainSound(int samp, float time) { return vec2(float(samp) / 16384.0, "
        "texture(iChannel0, vec3(1, 0, 0)).r); }";
    project.sound->channels[0].cubeA = true;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    Ftoy::App::SoundPlayback sound(true);
    sound.publish(true, renderer);
    const auto service = [&]
    {
        renderer.render(1, 1, {}, true, [&] { sound.service(renderer, {}, error); });
    };
    service();
    sound.reset(renderer);
    for (int i = 0; i < 2000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
        service();
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GE(sound.getQueuedFrames(), Ftoy::Audio::targetQueuedFrames);
    std::array<float, 4> samples {};
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], 0.0f);
    EXPECT_FLOAT_EQ(samples[1], 0.25f);
    EXPECT_FLOAT_EQ(samples[2], 1.0f / 16384.0f);
    ASSERT_TRUE(renderer.render(2, 2, {}, true, [&] { sound.service(renderer, {}, error); }));
    EXPECT_EQ(sound.getPlaybackCursor(), 2u);
    ASSERT_TRUE(sound.setPaused(true));
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_EQ(sound.getPlaybackCursor(), 2u);
    EXPECT_EQ(samples, (std::array<float, 4> {}));
    ASSERT_TRUE(sound.setPaused(false));
    auto underrun = std::vector<float>(5000 * Ftoy::Audio::channelCount);
    ASSERT_TRUE(sound.consumeDeterministic(underrun));
    const auto cursor = sound.getPlaybackCursor();
    ASSERT_EQ(cursor, 5002u);
    for (int i = 0; i < 2000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
        service();
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GE(sound.getQueuedFrames(), Ftoy::Audio::targetQueuedFrames);
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], static_cast<float>(cursor) / 16384.0f);
    ASSERT_TRUE(sound.consumeDeterministic(underrun));
    const auto secondCursor = sound.getPlaybackCursor();
    for (int i = 0; i < 2000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
        service();
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GE(sound.getQueuedFrames(), Ftoy::Audio::targetQueuedFrames);
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], static_cast<float>(secondCursor) / 16384.0f);
    sound.reset(renderer);
    EXPECT_EQ(sound.getPlaybackCursor(), 0u);
    for (int i = 0; i < 2000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
        service();
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GE(sound.getQueuedFrames(), Ftoy::Audio::targetQueuedFrames);
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], 0.0f);
    project.sound->source = "vec2 mainSound(int samp, float time) { return vec2(0.75); }";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    sound.publish(true, renderer);
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], 2.0f / 16384.0f);
    project.sound->source = "vec2 mainSound(int samp, float time) { return invalid; }";
    EXPECT_FALSE(renderer.compile(project, error));
    error.clear();
    ASSERT_TRUE(sound.consumeDeterministic(underrun));
    for (int i = 0; i < 2000 && sound.getQueuedFrames() == 0; ++i)
        service();
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GT(sound.getQueuedFrames(), 0u);
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], 0.75f);
    project.sound.reset();
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    sound.publish(false, renderer);
    EXPECT_EQ(sound.getPlaybackCursor(), 0u);
    EXPECT_FALSE(sound.consumeDeterministic(samples));
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.5); }";
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    sound.publish(true, renderer);
    for (int i = 0; i < 2000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
    {
        renderer.render(2, 2, {}, true, [&] { sound.service(renderer, {}, error); });
    }
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_FLOAT_EQ(samples[0], 0.5f);
}

TEST_F(ImageRendererTest, SoundPlaybackPrefillsWithOneUsableReadbackSlot)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.5); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    for (int i = 0; i < Ftoy::Audio::readbackSlotCount - 1; ++i)
    {
        glBindBuffer(GL_TEXTURE_2D, 0);
        ASSERT_FALSE(renderer.submitSound(0, {}, error));
        ASSERT_FALSE(error.empty());
    }
    Ftoy::App::SoundPlayback sound(true);
    sound.publish(true, renderer);
    error.clear();
    for (int i = 0; i < 5000 && sound.getQueuedFrames() < Ftoy::Audio::targetQueuedFrames; ++i)
        renderer.render(1, 1, {}, true, [&] { sound.service(renderer, {}, error); });
    ASSERT_TRUE(error.empty()) << error;
    ASSERT_GE(sound.getQueuedFrames(), Ftoy::Audio::targetQueuedFrames);
    std::array<float, 2> samples {};
    ASSERT_TRUE(sound.consumeDeterministic(samples));
    EXPECT_EQ(samples, (std::array { 0.5f, 0.5f }));
}

TEST_F(ImageRendererTest, SoundPlaybackReportsAllReadbackSlotsUnusable)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0); }";
    project.sound.emplace().source = "vec2 mainSound(int samp, float time) { return vec2(0.5); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    for (int i = 0; i < Ftoy::Audio::readbackSlotCount; ++i)
    {
        glBindBuffer(GL_TEXTURE_2D, 0);
        ASSERT_FALSE(renderer.submitSound(0, {}, error));
        ASSERT_FALSE(error.empty());
    }
    Ftoy::App::SoundPlayback sound(true);
    sound.publish(true, renderer);
    error.clear();
    renderer.render(1, 1, {}, true, [&] { sound.service(renderer, {}, error); });
    EXPECT_EQ(error, "Sound readback resources unavailable");
}

TEST_F(ImageRendererTest, GeneratedVolumeReadsVoxelCentersAndRedOnly)
{
    ImageProject project;
    project.volumeA.emplace();
    project.volumeA->source = R"(
void mainVolume(out vec4 c, in vec3 p) {
    c = vec4((p.x + 2.0*p.y + 4.0*p.z) / 1024.0, 0.75, 0.5, 0.25);
})";
    project.image.channels[0].volumeA = true;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    vec4 v = texelFetch(iChannel0, ivec3(1,2,3), 0);
    c = vec4(texelFetch(iChannel0, ivec3(0), 0).r, v.r,
             texelFetch(iChannel0, ivec3(127), 0).r, v.a);
    if (v.g != 0.0 || v.b != 0.0) c = vec4(1, 0, 0, 0);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto result = pixel(renderer);
    EXPECT_NEAR(result[0], 1, 1);
    EXPECT_NEAR(result[1], 5, 1);
    EXPECT_NEAR(result[2], 222, 1);
    EXPECT_EQ(result[3], 255);
}

TEST_F(ImageRendererTest, GeneratedVolumeFeedbackUsesPreviousCompleteVolumeAndResets)
{
    ImageProject project;
    project.volumeA.emplace();
    project.volumeA->channels[0].volumeA = true;
    project.volumeA->channels[0].filter = ImageChannel::Filter::Nearest;
    project.volumeA->source = R"(
void mainVolume(out vec4 c, in vec3 p) {
    float v = iFrame == 0 ? (p.z < 64.0 ? 0.125 : 0.375) :
        texelFetch(iChannel0, ivec3(int(p.x), int(p.y), 127-int(p.z)), 0).r;
    c = vec4(v, 1, 1, 1);
})";
    project.image.channels[0].volumeA = true;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    c = vec4(texelFetch(iChannel0,ivec3(0,0,0),0).r,
             texelFetch(iChannel0,ivec3(127,127,127),0).r,0,1);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    auto value = texturePixel(renderer.getTexture());
    EXPECT_NEAR(value[0], 0.125, 0.005);
    EXPECT_NEAR(value[1], 0.375, 0.005);
    frame.frame = 1;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    value = texturePixel(renderer.getTexture());
    EXPECT_NEAR(value[0], 0.375, 0.005);
    EXPECT_NEAR(value[1], 0.125, 0.005);
    EXPECT_FALSE(renderer.render(1, 1, frame, false));
    EXPECT_FALSE(renderer.render(0, 1, frame));
    ASSERT_TRUE(renderer.render(2, 1, frame));
    value = texturePixel(renderer.getTexture(), 2, 1);
    EXPECT_NEAR(value[0], 0.125, 0.005);
    EXPECT_NEAR(value[1], 0.375, 0.005);
    project.volumeA->source += "\n invalid syntax";
    auto diagnostics = std::vector<Ftoy::Render::ShaderDiagnostic> {};
    EXPECT_FALSE(renderer.compile(project, error, &diagnostics));
    ASSERT_FALSE(diagnostics.empty()) << error;
    EXPECT_EQ(diagnostics.front().source, Ftoy::Render::ShaderSource::VolumeA);
    ASSERT_TRUE(renderer.render(1, 1, frame));
    value = texturePixel(renderer.getTexture());
    EXPECT_NEAR(value[0], 0.375, 0.005);
    renderer.restart();
    frame.frame = 0;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    value = texturePixel(renderer.getTexture());
    EXPECT_NEAR(value[0], 0.125, 0.005);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, GeneratedVolumeSupportsResolutionSignedValuesAndMipHistory)
{
    ImageProject project;
    project.volumeA.emplace();
    project.volumeA->channels[0].volumeA = true;
    project.volumeA->channels[0].filter = ImageChannel::Filter::Mipmap;
    project.volumeA->source = R"(
void mainVolume(out vec4 c, in vec3 p) {
    bool resolution = all(equal(iResolution,vec3(128))) && all(equal(iChannelResolution[0],vec3(128)));
    float previous = textureLod(iChannel0,vec3(0.5),3.0).r;
    c = vec4(resolution ? previous + 2.0 : -9.0, 0.5, 0.5, 0.5);
})";
    project.image.channels[0].volumeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Mipmap;
    project.image.source = R"(
void mainImage(out vec4 c, in vec2 p) {
    float v = textureLod(iChannel0,vec3(0.5),3.0).r;
    c = vec4(v / 8.0, 0, 0, 1);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 64, 1);
    EXPECT_NEAR(pixel(renderer)[0], 128, 1);
    renderer.restart();
    EXPECT_NEAR(pixel(renderer)[0], 64, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, GeneratedVolumeIsOrderedBetweenCubeAndImage)
{
    ImageProject project;
    project.buffers[0].emplace();
    project.buffers[0]->channels[0].volumeA = true;
    project.buffers[0]->source = R"(
void mainImage(out vec4 c,in vec2 p) { c=vec4(texelFetch(iChannel0,ivec3(0),0).r + 0.125,0,0,1); }
)";
    project.cubeA.emplace();
    project.cubeA->channels[0].buffer = 0;
    project.cubeA->channels[1].volumeA = true;
    project.cubeA->source = R"(
void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d) {
    c=texture(iChannel0,vec2(0.5))+texelFetch(iChannel1,ivec3(0),0);
}
)";
    project.volumeA.emplace();
    project.volumeA->channels[0].cubeA = true;
    project.volumeA->source = R"(
void mainVolume(out vec4 c,in vec3 p) { c=texture(iChannel0,vec3(1,0,0))+vec4(0.125,0,0,0); }
)";
    project.image.channels[0].volumeA = true;
    project.image.source = "void mainImage(out vec4 c,in vec2 p){c=texelFetch(iChannel0,ivec3(0),0);}";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 64, 1);
    EXPECT_NEAR(pixel(renderer)[0], 191, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, GeneratedVolumePreservesSignedHdrAndIndependentSamplers)
{
    ImageProject project;
    project.volumeA.emplace().source = R"(
float fragmentoyVolumeLayer = 0.0;
void mainVolume(out vec4 c,in vec3 p) { c=vec4(p.x < 64.0 ? -2.0 : 2.0, 1, 1, 1); }
)";
    for (auto& channel : project.image.channels)
        channel.volumeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.channels[0].repeat = true;
    project.image.channels[1].filter = ImageChannel::Filter::Linear;
    project.image.channels[1].repeat = false;
    project.image.source = R"(
void mainImage(out vec4 c,in vec2 p) {
    float lo=texelFetch(iChannel0,ivec3(0,127,0),0).r;
    float hi=texelFetch(iChannel0,ivec3(127,0,127),0).r;
    float a=texture(iChannel0,vec3(1.01,0.5,0.5)).r;
    float b=texture(iChannel1,vec3(1.01,0.5,0.5)).r;
    float middle=texture(iChannel1,vec3(0.5,0.5,0.5)).r;
    c=vec4(lo==-2.0 && hi==2.0 && a==-2.0 && b==2.0 && abs(middle)<0.001 ? 1.0 : 0.0,0,0,1);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer)[0], 255);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, SoundSamplesCurrentGeneratedVolume)
{
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c,vec2 p){c=vec4(0);}";
    project.volumeA.emplace().source = "void mainVolume(out vec4 c,vec3 p){c=vec4(0.375);}";
    project.sound.emplace().source = R"(
vec2 mainSound(int samp,float time) { return vec2(texelFetch(iChannel0,ivec3(127,1,127),0).r); }
)";
    project.sound->channels[0].volumeA = true;
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    ASSERT_TRUE(renderer.submitSound(0, {}, error)) << error;
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(awaitSound(renderer, block, error)) << error;
    EXPECT_NEAR(block.samples[0], 0.375, 0.001);
}

TEST_F(ImageRendererTest, GeneratedVolumeReplacementAndInvalidChannelsAreTransactional)
{
    ImageProject project;
    project.volumeA.emplace();
    project.volumeA->channels[0].volumeA = true;
    project.volumeA->source = R"(
void mainVolume(out vec4 c,vec3 p){ c=texelFetch(iChannel0,ivec3(p),0)+vec4(0.125,0,0,0); }
)";
    project.image.channels[0].volumeA = true;
    project.image.source = "void mainImage(out vec4 c,vec2 p){c=texelFetch(iChannel0,ivec3(0),0);}";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 32, 1);
    EXPECT_NEAR(pixel(renderer)[0], 64, 1);
    auto invalid = project;
    invalid.volumeA.reset();
    EXPECT_FALSE(renderer.compile(invalid, error));
    EXPECT_NEAR(pixel(renderer)[0], 96, 1);
    invalid = project;
    invalid.image.channels[0].cubeA = true;
    EXPECT_FALSE(renderer.compile(invalid, error));
    EXPECT_NEAR(pixel(renderer)[0], 128, 1);
    invalid = project;
    invalid.image.channels[0].volumeA = false;
    invalid.image.channels[0].width = 1;
    invalid.image.channels[0].height = 1;
    invalid.image.channels[0].pixels[0] = {255, 0, 0, 255};
    EXPECT_FALSE(renderer.compile(invalid, error));
    EXPECT_NEAR(pixel(renderer)[0], 160, 1);
    project.common = "float bad = ;";
    auto diagnostics = std::vector<Ftoy::Render::ShaderDiagnostic> {};
    EXPECT_FALSE(renderer.compile(project, error, &diagnostics));
    EXPECT_TRUE(std::ranges::any_of(diagnostics, [](const auto& diagnostic)
    {
        return diagnostic.source == Ftoy::Render::ShaderSource::Common && diagnostic.line == 1;
    }));
    EXPECT_NEAR(pixel(renderer)[0], 191, 1);
    project.common.clear();
    ++project.volumeGeneration;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_NEAR(pixel(renderer)[0], 32, 1);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, GeneratedVolumeWrapsAndClampsAllAxesIndependently)
{
    ImageProject project;
    project.volumeA.emplace().source = R"(
void mainVolume(out vec4 c,vec3 p) {
    c=vec4((p.x>=64.0 ? 0.125 : 0.0)+(p.y>=64.0 ? 0.25 : 0.0)+(p.z>=64.0 ? 0.5 : 0.0));
})";
    project.image.channels[0].volumeA = true;
    project.image.channels[0].filter = ImageChannel::Filter::Nearest;
    project.image.channels[0].repeat = true;
    project.image.channels[1] = project.image.channels[0];
    project.image.channels[1].repeat = false;
    project.image.source = R"(
void mainImage(out vec4 c,vec2 p) {
    vec3 x=vec3(1.01,0.25,0.25), y=vec3(0.25,1.01,0.25), z=vec3(0.25,0.25,1.01);
    bool ok=texture(iChannel0,x).r==0.0 && texture(iChannel0,y).r==0.0 && texture(iChannel0,z).r==0.0 &&
        texture(iChannel1,x).r==0.125 && texture(iChannel1,y).r==0.25 && texture(iChannel1,z).r==0.5;
    c=vec4(ok ? 1.0 : 0.0,0,0,1);
})";
    ImageRenderer renderer;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    EXPECT_EQ(pixel(renderer)[0], 255);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(ImageRendererTest, PendingPreparationKeepsPublishedProgramAndRejectsOldGeneration)
{
    std::promise<void> entered;
    std::promise<void> proceed;
    const auto released = proceed.get_future().share();
    auto count = 0;
    ImageRenderer renderer([&](const auto& input)
    {
        if (++count == 2)
        {
            entered.set_value();
            released.wait();
        }
        return Ftoy::Render::prepareShader(input);
    });
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0, 1, 0, 1); }";
    const auto old = renderer.submitPreparation(project);
    const auto started = entered.get_future().wait_for(std::chrono::seconds(5));
    EXPECT_EQ(started, std::future_status::ready);
    EXPECT_FALSE(renderer.pollPreparation().has_value());
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    project.image.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0, 0, 1, 1); }";
    const auto current = renderer.submitPreparation(project);
    proceed.set_value();
    EXPECT_FALSE(renderer.waitPreparation(old, std::chrono::seconds(5)).has_value());
    auto prepared = renderer.waitPreparation(current, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(renderer.publishPrepared(project, std::move(*prepared), error)) << error;
    Ftoy::Render::ShaderPreparationResult outdated;
    outdated.generation = old;
    auto duration = 42.0;
    EXPECT_FALSE(renderer.publishPrepared(project, std::move(outdated), error, nullptr, &duration));
    EXPECT_DOUBLE_EQ(duration, 42.0);
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 0, 255, 255}));
}

TEST_F(ImageRendererTest, PreparationFailureHasNoDriverTime)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    const auto generation = renderer.submitPreparation(project);
    auto prepared = renderer.waitPreparation(generation, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_EQ(prepared->shaders.size(), 1u);
    prepared->shaders[0].error = "preparation failed";
    auto duration = 42.0;
    std::string error;
    EXPECT_FALSE(renderer.publishPrepared(project, std::move(*prepared), error, nullptr, &duration));
    EXPECT_NE(error.find("preparation failed"), std::string::npos);
    EXPECT_DOUBLE_EQ(duration, 0.0);
}

TEST_F(ImageRendererTest, DriverCompilationFailureIsClassifiedAndRetainsPreviousProgram)
{
    ImageRenderer renderer;
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto generation = renderer.submitPreparation(project);
    auto prepared = renderer.waitPreparation(generation, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_EQ(prepared->shaders.size(), 1u);
    ASSERT_TRUE(prepared->shaders[0].error.empty()) << prepared->shaders[0].error;
    prepared->shaders[0].source = "invalid driver shader";
    bool shaderFailure = false;
    EXPECT_FALSE(renderer.publishPrepared(project, *prepared, error, nullptr, nullptr, &shaderFailure));
    EXPECT_TRUE(shaderFailure);
    EXPECT_NE(error.find("driver"), std::string::npos) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

struct SpecializationFailureCalls
{
    PFNGLSPECIALIZESHADERPROC core = __glewSpecializeShader;
    PFNGLSPECIALIZESHADERARBPROC arb = __glewSpecializeShaderARB;
    int count = 0;
    ~SpecializationFailureCalls();
};

static SpecializationFailureCalls* specializationFailureCalls = nullptr;

static void GLAPIENTRY failFragmentSpecialization(const GLuint shader, const GLchar* entry,
    const GLuint count, const GLuint* indices, const GLuint* values)
{
    assert(specializationFailureCalls != nullptr);
    auto& calls = *specializationFailureCalls;
    if (++calls.count == 2)
    {
        glEnable(0);
        return;
    }
    if (GLEW_VERSION_4_6 && calls.core != nullptr)
        calls.core(shader, entry, count, indices, values);
    else
        calls.arb(shader, entry, count, indices, values);
}

SpecializationFailureCalls::~SpecializationFailureCalls()
{
    __glewSpecializeShader = core;
    __glewSpecializeShaderARB = arb;
    specializationFailureCalls = nullptr;
}

TEST_F(ImageRendererTest, SpirvSpecializationFailureIsClassifiedAndRetainsPreviousProgram)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    const auto generation = renderer.submitPreparation(project);
    auto prepared = renderer.waitPreparation(generation, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    SpecializationFailureCalls calls;
    specializationFailureCalls = &calls;
    __glewSpecializeShader = failFragmentSpecialization;
    __glewSpecializeShaderARB = failFragmentSpecialization;
    bool shaderFailure = false;
    EXPECT_FALSE(renderer.publishPrepared(project, *prepared, error, nullptr, nullptr, &shaderFailure));
    EXPECT_EQ(calls.count, 2);
    EXPECT_TRUE(shaderFailure);
    EXPECT_NE(error.find("specialize"), std::string::npos) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

TEST_F(ImageRendererTest, CapturesShaderLimitsFromCurrentContext)
{
    Ftoy::Render::ShaderLimits captured;
    ImageRenderer renderer([&](const auto& input)
    {
        captured = input.limits;
        return Ftoy::Render::prepareShader(input);
    });
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    const auto generation = renderer.submitPreparation(project);
    const auto prepared = renderer.waitPreparation(generation, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(prepared->error.empty()) << prepared->error;
    ASSERT_EQ(prepared->shaders.size(), 1u);
    ASSERT_TRUE(prepared->shaders.front().error.empty()) << prepared->shaders.front().error;

    const auto expectLimit = [](const GLenum name, const int actual)
    {
        GLint expected = 0;
        glGetIntegerv(name, &expected);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        EXPECT_EQ(actual, expected) << name;
    };
    expectLimit(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, captured.fragmentUniformComponents);
    expectLimit(GL_MAX_TEXTURE_IMAGE_UNITS, captured.textureImageUnits);
    expectLimit(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, captured.combinedTextureImageUnits);
    expectLimit(GL_MAX_DRAW_BUFFERS, captured.drawBuffers);
    expectLimit(GL_MAX_VERTEX_UNIFORM_COMPONENTS, captured.vertexUniformComponents);
    expectLimit(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, captured.vertexTextureImageUnits);
    expectLimit(GL_MAX_VERTEX_ATTRIBS, captured.vertexAttribs);
    expectLimit(GL_MAX_VARYING_FLOATS, captured.varyingFloats);
    expectLimit(GL_MAX_FRAGMENT_INPUT_COMPONENTS, captured.fragmentInputComponents);
    expectLimit(GL_MAX_VERTEX_OUTPUT_COMPONENTS, captured.vertexOutputComponents);
    expectLimit(GL_MIN_PROGRAM_TEXEL_OFFSET, captured.minProgramTexelOffset);
    expectLimit(GL_MAX_PROGRAM_TEXEL_OFFSET, captured.maxProgramTexelOffset);
    expectLimit(GL_MAX_FRAGMENT_IMAGE_UNIFORMS, captured.fragmentImageUniforms);
    expectLimit(GL_MAX_FRAGMENT_ATOMIC_COUNTERS, captured.fragmentAtomicCounters);
    expectLimit(GL_MAX_SAMPLES, captured.samples);
}

TEST_F(ImageRendererTest, SpirvMatchesGlslForPassesAndManagedUniforms)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ImageProject project;
    project.common = "float factor() { return 0.25; }";
    project.buffers[0].emplace();
    project.buffers[0]->source = "void mainImage(out vec4 c, vec2 p) { c = vec4(iTime, factor(), 0, 1); }";
    project.image.channels[0].buffer = 0;
    auto& cube = project.image.channels[1];
    cube.kind = Ftoy::Render::StaticMediaKind::Cubemap;
    cube.width = cube.height = 1;
    for (auto& face : cube.pixels)
        face = { 0, 64, 0, 255 };
    auto& volume = project.image.channels[2];
    volume.kind = Ftoy::Render::StaticMediaKind::Volume;
    volume.width = volume.height = volume.depth = 1;
    volume.pixels[0] = { 0, 0, 128, 255 };
    const std::array<std::uint8_t, 4> videoPixel { 32, 64, 96, 255 };
    auto& video = project.image.channels[3];
    video.videoId = 73;
    video.width = video.height = 1;
    video.videoFirstFrame = videoPixel;
    project.image.source = R"(
uniform float custom;
void mainImage(out vec4 c, vec2 p) {
    c = texture(iChannel0, vec2(0.5)) + texture(iChannel1, vec3(1, 0, 0)) * 0.1 +
        texture(iChannel2, vec3(0.5)) * 0.1 + texture(iChannel3, vec2(0.5)) * 0.1 +
        vec4(custom, iChannelResolution[0].x * 0.125, iChannelTime[1], 0);
})";
    ImageFrame frame;
    frame.time = 0.5f;
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    const auto expected = texturePixel(renderer.getTexture());
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    const auto actual = texturePixel(renderer.getTexture());
    for (std::size_t i = 0; i < actual.size(); ++i)
        EXPECT_NEAR(actual[i], expected[i], 1.0f / 255.0f) << i;
    project.image.source = "invalid shader";
    EXPECT_FALSE(renderer.compile(project, error));
    ASSERT_TRUE(renderer.render(1, 1, frame));
    const auto retained = texturePixel(renderer.getTexture());
    for (std::size_t i = 0; i < retained.size(); ++i)
        EXPECT_NEAR(retained[i], actual[i], 1.0f / 255.0f) << i;
}

TEST_F(ImageRendererTest, SpirvPreservesFeedbackOrderingAfterFailedRecompile)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    auto project = feedbackProject();
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 1.0f);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 2.0f);

    project.image.source = "invalid shader";
    EXPECT_FALSE(renderer.compile(project, error));
    ASSERT_TRUE(renderer.render(1, 1, {}));
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(0))[0], 4.0f);
    EXPECT_FLOAT_EQ(texturePixel(renderer.getBufferTexture(1))[0], 8.0f);
    EXPECT_NEAR(texturePixel(renderer.getTexture())[0], 8.0f / 32.0f, 1.0f / 255.0f);
}

TEST_F(ImageRendererTest, SpirvOptimizationSelectionInvalidatesOnlyActiveSpirvRequests)
{
    using Ftoy::Render::SpirvOptimization;
    auto captured = SpirvOptimization::Conservative;
    ImageRenderer renderer([&](const auto& input)
    {
        captured = input.spirvOptimization;
        return Ftoy::Render::prepareShader(input);
    });
    EXPECT_EQ(renderer.getSpirvOptimization(), SpirvOptimization::Conservative);
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1); }";
    const auto glsl = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvOptimization(SpirvOptimization::Performance));
    EXPECT_FALSE(renderer.setSpirvOptimization(SpirvOptimization::Performance));
    ASSERT_TRUE(renderer.waitPreparation(glsl, std::chrono::seconds(5)).has_value());

    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    const auto old = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvOptimization(SpirvOptimization::Size));
    EXPECT_FALSE(renderer.waitPreparation(old, std::chrono::seconds(5)).has_value());
    const auto current = renderer.submitPreparation(project);
    EXPECT_FALSE(renderer.setSpirvOptimization(SpirvOptimization::Size));
    const auto result = renderer.waitPreparation(current, std::chrono::seconds(5));
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->error.empty()) << result->error;
    ASSERT_EQ(result->shaders.size(), 1u);
    ASSERT_TRUE(result->shaders.front().error.empty()) << result->shaders.front().error;
    EXPECT_EQ(captured, SpirvOptimization::Size);
    std::string error;
    EXPECT_TRUE(renderer.publishPrepared(project, *result, error)) << error;
}

TEST_F(ImageRendererTest, DontInlineInvalidatesOnlyActiveSpirvRequests)
{
    bool captured = false;
    ImageRenderer renderer([&](const auto& input)
    {
        captured = input.spirvDontInline;
        return Ftoy::Render::prepareShader(input);
    });
    EXPECT_FALSE(renderer.getSpirvDontInline());
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(p, 0, 1); }";
    const auto glsl = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvDontInline(true));
    EXPECT_FALSE(renderer.setSpirvDontInline(true));
    ASSERT_TRUE(renderer.waitPreparation(glsl, std::chrono::seconds(5)).has_value());

    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    const auto old = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvDontInline(false));
    EXPECT_FALSE(renderer.waitPreparation(old, std::chrono::seconds(5)).has_value());
    const auto current = renderer.submitPreparation(project);
    const auto result = renderer.waitPreparation(current, std::chrono::seconds(5));
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->error.empty()) << result->error;
    EXPECT_FALSE(captured);
    EXPECT_FALSE(renderer.getSpirvDontInline());
    EXPECT_TRUE(renderer.setSpirvDontInline(true));
    const auto marked = renderer.submitPreparation(project);
    const auto prepared = renderer.waitPreparation(marked, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(prepared->error.empty()) << prepared->error;
    ASSERT_EQ(prepared->shaders.size(), 1u);
    ASSERT_TRUE(prepared->shaders.front().error.empty()) << prepared->shaders.front().error;
    EXPECT_TRUE(captured);
    EXPECT_NE(prepared->shaders.front().optimizedDisassembly.find(" DontInline "), std::string::npos);
}

TEST_F(ImageRendererTest, DontUnrollInvalidatesOnlyActiveSpirvRequests)
{
    bool captured = false;
    ImageRenderer renderer([&](const auto& input)
    {
        captured = input.spirvDontUnroll;
        return Ftoy::Render::prepareShader(input);
    });
    EXPECT_FALSE(renderer.getSpirvDontUnroll());
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { float s = 0.0; for (int i = 0; i < iFrame; ++i) s += sin(p.x + float(i)); c = vec4(s); }";
    const auto glsl = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvDontUnroll(true));
    EXPECT_FALSE(renderer.setSpirvDontUnroll(true));
    ASSERT_TRUE(renderer.waitPreparation(glsl, std::chrono::seconds(5)).has_value());

    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    const auto old = renderer.submitPreparation(project);
    EXPECT_TRUE(renderer.setSpirvDontUnroll(false));
    EXPECT_FALSE(renderer.waitPreparation(old, std::chrono::seconds(5)).has_value());
    const auto current = renderer.submitPreparation(project);
    const auto result = renderer.waitPreparation(current, std::chrono::seconds(5));
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->error.empty()) << result->error;
    EXPECT_FALSE(captured);
    EXPECT_FALSE(renderer.getSpirvDontUnroll());
    EXPECT_TRUE(renderer.setSpirvDontUnroll(true));
    const auto marked = renderer.submitPreparation(project);
    const auto prepared = renderer.waitPreparation(marked, std::chrono::seconds(5));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(prepared->error.empty()) << prepared->error;
    ASSERT_EQ(prepared->shaders.size(), 1u);
    ASSERT_TRUE(prepared->shaders.front().error.empty()) << prepared->shaders.front().error;
    EXPECT_TRUE(captured);
    EXPECT_NE(prepared->shaders.front().optimizedDisassembly.find("DontUnroll"), std::string::npos);
}

TEST(SpirvCapabilityTest, RequiresAdvertisedFormatAndUsableCoreOrArbFunctions)
{
    EXPECT_TRUE(ImageRenderer::isSpirvCapabilityUsable(true, false, true, true, false, true));
    EXPECT_TRUE(ImageRenderer::isSpirvCapabilityUsable(false, true, true, false, true, true));
    EXPECT_FALSE(ImageRenderer::isSpirvCapabilityUsable(true, false, true, true, false, false));
    EXPECT_FALSE(ImageRenderer::isSpirvCapabilityUsable(true, false, false, true, false, true));
    EXPECT_FALSE(ImageRenderer::isSpirvCapabilityUsable(true, false, true, false, false, true));
    EXPECT_FALSE(ImageRenderer::isSpirvCapabilityUsable(false, true, true, false, false, true));
    EXPECT_FALSE(ImageRenderer::isSpirvCapabilityUsable(false, false, true, true, true, true));
}

TEST_F(ImageRendererTest, SpirvSupportsEveryPassAndInternalUniforms)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ImageProject project;
    for (auto& buffer : project.buffers)
    {
        buffer.emplace();
        buffer->source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0.125, 0, 0, 1); }";
    }
    project.cubeA.emplace();
    project.cubeA->source = "void mainCubemap(out vec4 c, vec2 p, vec3 o, vec3 d) { c = vec4(abs(d), 1); }";
    project.volumeA.emplace();
    project.volumeA->source = "void mainVolume(out vec4 c, vec3 p) { c = vec4(p.z / 128.0, 0, 0, 1); }";
    project.sound.emplace();
    project.sound->source = "vec2 mainSound(int samp, float time) { return vec2(float(samp) * 0.0 + time); }";
    project.image.channels[0].cubeA = true;
    project.image.channels[1].volumeA = true;
    project.image.channels[2].buffer = 3;
    project.image.source = R"(
void mainImage(out vec4 c, vec2 p) {
    c = vec4(texture(iChannel0, vec3(1,0,0)).r,
             texture(iChannel1, vec3(0.5)).r, texture(iChannel2, vec2(0.5)).r, 1);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    const auto expected = texturePixel(renderer.getTexture());
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.render(1, 1, {}));
    const auto actual = texturePixel(renderer.getTexture());
    for (std::size_t i = 0; i < actual.size(); ++i)
        EXPECT_NEAR(actual[i], expected[i], 1.0f / 255.0f) << i;
    ASSERT_TRUE(renderer.submitSound(37, {}, error)) << error;
    glFinish();
    Ftoy::Render::SoundBlock block;
    ASSERT_TRUE(renderer.pollSound(block, error)) << error;
    EXPECT_EQ(block.firstSample, 37u);
    EXPECT_NEAR(block.samples[0], 37.0f / 44100.0f, 0.0001f);
    EXPECT_NEAR(block.samples[1], 37.0f / 44100.0f, 0.0001f);
}

TEST_F(ImageRendererTest, SpirvModeSwitchSupersedesPendingGlslPreparation)
{
    std::promise<void> entered;
    std::promise<void> proceed;
    const auto released = proceed.get_future().share();
    auto calls = 0;
    ImageRenderer renderer([&](const auto& input)
    {
        if (++calls == 2)
        {
            entered.set_value();
            released.wait();
        }
        return Ftoy::Render::prepareShader(input);
    });
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(0, 1, 0, 1); }";
    const auto old = renderer.submitPreparation(project);
    EXPECT_EQ(entered.get_future().wait_for(std::chrono::seconds(5)), std::future_status::ready);
    EXPECT_TRUE(renderer.setSpirvEnabled(true));
    const auto current = renderer.submitPreparation(project);
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    proceed.set_value();
    EXPECT_FALSE(renderer.waitPreparation(old, std::chrono::seconds(5)).has_value());
    auto prepared = renderer.waitPreparation(current, std::chrono::seconds(10));
    ASSERT_TRUE(prepared.has_value());
    ASSERT_TRUE(renderer.publishPrepared(project, std::move(*prepared), error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 255, 0, 255}));
}

TEST_F(ImageRendererTest, SpirvRejectsUnsupportedSamplerAndUniformBlock)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    project.image.source = R"(
uniform sampler2D customSampler;
void mainImage(out vec4 c, vec2 p) { c = texture(customSampler, vec2(0.5)); }
)";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Unsupported sampler"), std::string::npos) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    project.image.source = R"(
layout(std140) uniform CustomBlock { float value; };
void mainImage(out vec4 c, vec2 p) { c = vec4(value); }
)";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Uniform blocks are unsupported"), std::string::npos) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

TEST_F(ImageRendererTest, SpirvPartiallyActiveArraysDoNotOverwriteUserUniforms)
{
    ImageRenderer renderer;
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    ImageProject project;
    project.image.source = R"(
uniform vec4 userValue;
void mainImage(out vec4 c, vec2 p) {
    c = userValue + vec4(iChannelTime[1], iChannelResolution[2].x, iTime * 0.25, 1);
})";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ImageFrame frame;
    frame.time = 2.0f;
    ASSERT_TRUE(renderer.render(1, 1, frame));
    const auto value = texturePixel(renderer.getTexture());
    EXPECT_NEAR(value[0], 0.0f, 1.0f / 255.0f);
    EXPECT_NEAR(value[1], 0.0f, 1.0f / 255.0f);
    EXPECT_NEAR(value[2], 0.5f, 1.0f / 255.0f);
    EXPECT_NEAR(value[3], 1.0f, 1.0f / 255.0f);
}

TEST_F(ImageRendererTest, SpirvPreparationFailureDoesNotFallBackToGlsl)
{
    ImageRenderer renderer([](const auto& input)
    {
        if (input.spirv && input.source.find("triggerFailure") != std::string::npos)
        {
            Ftoy::Render::PreparedShader result;
            result.error = "injected failure";
            result.errorStage = "glslang";
            return result;
        }
        return Ftoy::Render::prepareShader(input);
    });
    if (!renderer.getSpirvSupported())
        GTEST_SKIP() << "OpenGL SPIR-V is unavailable";
    ImageProject project;
    project.image.source = "void mainImage(out vec4 c, vec2 p) { c = vec4(1, 0, 0, 1); }";
    std::string error;
    ASSERT_TRUE(renderer.compile(project, error)) << error;
    ASSERT_TRUE(renderer.setSpirvEnabled(true));
    project.image.source = "void mainImage(out vec4 c, vec2 p) { float triggerFailure = 1.0; c = vec4(triggerFailure); }";
    EXPECT_FALSE(renderer.compile(project, error));
    EXPECT_NE(error.find("Image (glslang, translated shader)"), std::string::npos) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}
