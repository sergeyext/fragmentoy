#include "ImageRenderer.hpp"
#include "ChannelAssets.hpp"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <gtest/gtest.h>
#include <array>
#include <string>

class ImageRendererTest : public ::testing::Test {
protected:
    GLFWwindow* window = nullptr;
    void SetUp() override {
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
    void TearDown() override {
        if (window) glfwDestroyWindow(window);
        glfwTerminate();
    }
    std::array<unsigned char, 4> pixel(ImageRenderer& renderer) {
        renderer.render(1, 1, {});
        std::array<unsigned char, 4> result{};
        glBindTexture(GL_TEXTURE_2D, renderer.texture());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    }
};

TEST_F(ImageRendererTest, FallbackAndCustomUniformAreZero) {
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    ASSERT_TRUE(renderer.compile("uniform float custom;\nvoid mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5)) + vec4(custom + iChannelResolution[0].x + iChannelTime[0] + p.x * 0.0); }", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 0, 0, 255}));
}

TEST_F(ImageRendererTest, FailedCompileKeepsPreviousProgram) {
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = vec4(1, 0, 0, 1); }", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
    EXPECT_FALSE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { broken }", channels, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{255, 0, 0, 255}));
}

TEST_F(ImageRendererTest, SamplesImageAndCubeFaces) {
    ImageRenderer renderer;
    std::array<ImageChannel, 4> channels{};
    channels[0].width = channels[0].height = 1;
    channels[0].pixels[0] = {10, 20, 30, 255};
    std::string error;
    ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, vec2(0.5)); }", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{10, 20, 30, 255}));
    channels[0].cube = true;
    for (int i = 0; i < 6; ++i) channels[0].pixels[i] = {static_cast<unsigned char>(20 + i * 30), 0, 0, 255};
    const std::array<std::string, 6> directions = {"vec3(1,0,0)", "vec3(-1,0,0)", "vec3(0,1,0)", "vec3(0,-1,0)", "vec3(0,0,1)", "vec3(0,0,-1)"};
    for (int i = 0; i < 6; ++i) {
        ASSERT_TRUE(renderer.compile("void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel0, " + directions[i] + "); }", channels, error)) << error;
        EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{static_cast<unsigned char>(20 + i * 30), 0, 0, 255})) << i;
    }
}

TEST(ChannelAssetsTest, BundledFilesDecode)
{
    const auto assets = channelAssets(FRAGMENTOY_RESOURCES);
    bool foundTexture = false;
    bool foundCube = false;
    for (const auto& asset : assets) {
        SCOPED_TRACE(asset.path.string());
        const auto channel = decodeChannel(asset, true);
        EXPECT_GT(channel.width, 0);
        EXPECT_GT(channel.height, 0);
        if (asset.cube) {
            foundCube = true;
            for (const auto& face : channel.pixels)
                EXPECT_EQ(face.size(), static_cast<std::size_t>(channel.width) * channel.height * 4);
        } else {
            foundTexture = true;
        }
    }
    EXPECT_TRUE(foundTexture);
    EXPECT_TRUE(foundCube);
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
)", {}, error));
    EXPECT_NE(error.find("Unsupported sampler"), std::string::npos) << error;
    EXPECT_FALSE(renderer.compile(R"(
uniform Params { vec4 color; };
void mainImage(out vec4 outputColor, in vec2 p) {
    outputColor = color;
}
)", {}, error));
    EXPECT_NE(error.find("Uniform blocks"), std::string::npos) << error;
    EXPECT_EQ(renderer.texture(), 0u);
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
                 iChannelResolution[1].x * 0.25, 1.0);
}
)", channels, error)) << error;
    EXPECT_EQ(pixel(renderer), (std::array<unsigned char, 4>{0, 50, 128, 255}));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}
