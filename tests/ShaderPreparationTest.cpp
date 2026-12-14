#include <gtest/gtest.h>

#include "Render/ShaderPreparation.hpp"


using namespace Ftoy::Render;

static ShaderPreparationInput input()
{
    ShaderPreparationInput value;
    value.limits = { 4096, 32, 192, 8 };
    value.samplers = { "sampler2D", "sampler3D", "samplerCube", "sampler2D" };
    value.common = "float brightness() { return 0.5; }";
    value.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(brightness() + iTime); }";
    return value;
}

TEST(ShaderPreparation, PreparesCompleteSourceAndReflection)
{
    const auto result = prepareShader(input());
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_NE(result.source.find("#version 430"), std::string::npos);
    EXPECT_NE(result.source.find("layout(location = 1)"), std::string::npos);
    EXPECT_TRUE(result.uniformNames.contains("iTime"));
    EXPECT_TRUE(result.uniformNames.contains("iChannel1"));
}

TEST(ShaderPreparation, ReportsAuthoredSourceError)
{
    auto value = input();
    value.source = "void mainImage(out vec4 c, in vec2 p) { invalid; }";
    const auto result = prepareShader(value);
    EXPECT_FALSE(result.error.empty());
    ASSERT_FALSE(result.diagnostics.empty());
    EXPECT_EQ(result.diagnostics.front().source, ShaderSource::Image);
    EXPECT_EQ(result.diagnostics.front().line, 1u);
}

TEST(ShaderPreparation, InternalUniformNameAvoidsAuthoredCollisions)
{
    auto value = input();
    value.passSource = ShaderSource::CubeA;
    value.common = "float fragmentoyCubeFace = 1.0;";
    value.source = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { c = vec4(d, 1.0); }";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyCubeFace_");
    EXPECT_TRUE(result.uniformNames.contains(result.internalName));
}

TEST(ShaderPreparation, SupportsInternalPassWrappers)
{
    auto value = input();
    value.passSource = ShaderSource::VolumeA;
    value.source = "void mainVolume(out vec4 c, in vec3 p) { c = vec4(p, 1.0); }";
    auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyVolumeLayer");

    value.passSource = ShaderSource::Sound;
    value.source = "vec2 mainSound(int samp, float time) { return vec2(time); }";
    result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyFirstSample");
}

TEST(ShaderPreparation, ReportsCommonErrors)
{
    auto value = input();
    value.common = "float brightness() { return missing; }";
    const auto result = prepareShader(value);
    ASSERT_FALSE(result.diagnostics.empty());
    EXPECT_EQ(result.diagnostics.front().source, ShaderSource::Common);
}
