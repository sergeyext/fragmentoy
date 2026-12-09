#include <array>
#include <string>

#include <gtest/gtest.h>

#include "Project/ShadertoyImport.hpp"


using namespace Ftoy::Project;

TEST(ShadertoyImport, PreservesSourcesAndResolvesInputsByOutputId)
{
    const auto json = R"({"info":{"name":"Example","username":"author","description":"desc"},"renderpass":[
      {"name":"Image","type":"image","code":"invalid GLSL\nnot compiled","outputs":[{"id":37}],"inputs":[
        {"channel":2,"type":"buffer","id":123,"sampler":{"filter":"point","wrap":"clamp"}},
        {"channel":0,"ctype":"texture","src":"/media/a/abc.png","sampler":{"filter":"mipmap","vflip":"false"}},
        {"channel":1,"ctype":"keyboard"}]},
      {"name":"Common","type":"common","code":"bad common","inputs":[],"outputs":[]},
      {"name":"Buffer B","type":"buffer","code":"buffer source","inputs":[],"outputs":[{"id":"123"}]}]})";
    const std::array assets { ShadertoyAsset { "abc", ChannelSource::Texture2D } };
    const auto result = importShadertoy(json, assets);
    EXPECT_TRUE(result.warnings.empty());
    EXPECT_EQ(result.project.metadata.title, "Example");
    EXPECT_EQ(result.project.metadata.author, "author");
    EXPECT_EQ(result.project.image.source, "invalid GLSL\nnot compiled");
    ASSERT_TRUE(result.project.common);
    EXPECT_EQ(*result.project.common, "bad common");
    ASSERT_TRUE(result.project.buffers[1]);
    EXPECT_EQ(result.project.buffers[1]->source, "buffer source");
    EXPECT_EQ(result.project.image.channels[0].assetId, "abc");
    EXPECT_EQ(result.project.image.channels[0].sampler.filter, ProjectSampler::Filter::Mipmap);
    EXPECT_FALSE(result.project.image.channels[0].flipY);
    EXPECT_EQ(result.project.image.channels[1].source, ChannelSource::Keyboard);
    const auto& buffer = result.project.image.channels[2];
    EXPECT_EQ(buffer.source, ChannelSource::Buffer);
    EXPECT_EQ(buffer.buffer, 1);
    EXPECT_EQ(buffer.sampler.filter, ProjectSampler::Filter::Nearest);
    EXPECT_FALSE(buffer.sampler.repeat);
    EXPECT_TRUE(buffer.flipY);
}

TEST(ShadertoyImport, ImportsCreationTimestampAsUtcDate)
{
    const auto json = R"({"info":{"date":"1709164800"},"renderpass":[
      {"name":"Image","type":"image","code":"x","inputs":[],"outputs":[]}]})";
    const auto result = importShadertoy(json, {});
    EXPECT_EQ(result.project.metadata.createdDate, "2024-02-29");
    const auto numeric = importShadertoy(R"({"info":{"date":1709251199},"renderpass":[
      {"name":"Image","type":"image","code":"x"}]})", {});
    EXPECT_EQ(numeric.project.metadata.createdDate, "2024-02-29");
    const auto invalid = importShadertoy(R"({"info":{"date":"invalid"},"renderpass":[
      {"name":"Image","type":"image","code":"x"}]})", {});
    EXPECT_TRUE(invalid.project.metadata.createdDate.empty());
    ASSERT_EQ(invalid.warnings.size(), 1);
    EXPECT_NE(invalid.warnings[0].find("info.date"), std::string::npos);
}

TEST(ShadertoyImport, ReportsUnsupportedFeaturesAndRejectsMalformedProjects)
{
    const auto json = R"({"renderpass":[
      {"name":"Image","type":"image","code":"x","outputs":[],"inputs":[
        {"channel":0,"ctype":"video"},
        {"channel":1,"ctype":"texture","src":"/media/a/missing.png"},
        {"channel":2,"ctype":"keyboard","sampler":{"filter":"unknown","srgb":"true"}}]},
      {"name":"Mystery","type":"unknown","code":"x"}]})";
    const auto result = importShadertoy(json, {});
    ASSERT_EQ(result.warnings.size(), 5);
    EXPECT_NE(result.warnings[0].find("Mystery"), std::string::npos);
    EXPECT_NE(result.warnings[1].find("Image channel 0"), std::string::npos);
    EXPECT_EQ(result.project.image.channels[0].source, ChannelSource::None);
    EXPECT_EQ(result.project.image.channels[1].source, ChannelSource::None);
    EXPECT_THROW(importShadertoy("{}", {}), std::exception);
    EXPECT_THROW(importShadertoy(R"({"renderpass":[]})", {}), std::exception);
}

TEST(ShadertoyImport, ImportsSupportedPassesAndStaticChannelKinds)
{
    const auto json = R"({"renderpass":[
      {"name":"Image","type":"image","code":"image","inputs":[
        {"channel":0,"ctype":"cubemap","id":400},
        {"channel":1,"ctype":"volume","id":401},
        {"channel":2,"ctype":"cubemap","src":"/media/a/cube.jpg"},
        {"channel":3,"ctype":"volume","src":"/media/a/vol.bin"}],"outputs":[]},
      {"name":"Cube A","type":"cubemap","code":"cube","inputs":[],"outputs":[{"id":400}]},
      {"name":"Volume A","type":"volume","code":"volume","inputs":[],"outputs":[{"id":401}]},
      {"name":"Sound","type":"sound","code":"sound","inputs":[],"outputs":[]},
      {"name":"Buffer A","type":"buffer","code":"a","inputs":[],"outputs":[]},
      {"name":"Buffer C","type":"buffer","code":"c","inputs":[],"outputs":[]},
      {"name":"Buffer D","type":"buffer","code":"d","inputs":[],"outputs":[]}]})";
    const std::array assets {
        ShadertoyAsset { "cube", ChannelSource::Cubemap },
        ShadertoyAsset { "vol", ChannelSource::Volume }
    };
    const auto result = importShadertoy(json, assets);
    EXPECT_TRUE(result.warnings.empty());
    ASSERT_TRUE(result.project.cubeA);
    ASSERT_TRUE(result.project.volumeA);
    ASSERT_TRUE(result.project.sound);
    EXPECT_EQ(result.project.cubeA->source, "cube");
    EXPECT_EQ(result.project.volumeA->source, "volume");
    EXPECT_EQ(result.project.sound->source, "sound");
    EXPECT_TRUE(result.project.buffers[0]);
    EXPECT_TRUE(result.project.buffers[2]);
    EXPECT_TRUE(result.project.buffers[3]);
    EXPECT_EQ(result.project.image.channels[0].source, ChannelSource::CubeA);
    EXPECT_EQ(result.project.image.channels[1].source, ChannelSource::VolumeA);
    EXPECT_EQ(result.project.image.channels[2].assetId, "cube");
    EXPECT_EQ(result.project.image.channels[3].assetId, "vol");
}

TEST(ShadertoyImport, WarnsAboutUnsupportedFlipForNonTextureChannels)
{
    const auto json = R"({"renderpass":[
      {"name":"Image","type":"image","code":"x","outputs":[],"inputs":[
        {"channel":0,"type":"buffer","id":1,"sampler":{"vflip":"false"}},
        {"channel":1,"ctype":"keyboard","sampler":{"vflip":false}}]},
      {"name":"Buffer A","type":"buffer","code":"x","inputs":[],"outputs":[{"id":1}]}]})";
    const auto result = importShadertoy(json, {});
    ASSERT_EQ(result.warnings.size(), 2);
    EXPECT_NE(result.warnings[0].find("Image channel 0: unsupported sampler vflip"), std::string::npos);
    EXPECT_NE(result.warnings[1].find("Image channel 1: unsupported sampler vflip"), std::string::npos);
    EXPECT_TRUE(result.project.image.channels[0].flipY);
    EXPECT_TRUE(result.project.image.channels[1].flipY);
}

TEST(ShadertoyImport, ImportsAnisotropyAndAcceptsDefaultBufferOrientation)
{
    const auto json = R"({"renderpass":[
      {"name":"Image","type":"image","code":"x","inputs":[
        {"channel":0,"type":"buffer","id":1,"sampler":{"anisotropy":"8","vflip":"true"}},
        {"channel":1,"type":"texture","src":"/media/a/abc.png","sampler":{"anisotropy":4}}]},
      {"name":"Buffer A","type":"buffer","code":"x","outputs":[{"id":1}]}]})";
    const std::array assets { ShadertoyAsset { "abc", ChannelSource::Texture2D } };
    const auto result = importShadertoy(json, assets);
    EXPECT_TRUE(result.warnings.empty());
    EXPECT_EQ(result.project.image.channels[0].sampler.anisotropy, 8);
    EXPECT_EQ(result.project.image.channels[1].sampler.anisotropy, 4);
}

TEST(ShadertoyImport, ResolvesSerializerInputIdsAndFilepaths)
{
    const auto json = R"({"renderpass":[
      {"name":"Image","type":"image","code":"x","inputs":[
        {"channel":0,"type":"texture","id":"4dXGR8","filepath":"/media/previz/buffer00.png"},
        {"channel":1,"type":"texture","id":"texture-id","filepath":"/media/a/abc.jpg"},
        {"channel":2,"type":"cubemap","id":"cube-id","filepath":"/media/a/cube.png"},
        {"channel":3,"type":"volume","id":"volume-id","filepath":"/media/a/vol.bin"}]},
      {"name":"Buffer A","type":"buffer","code":"x","outputs":[{"id":"4dXGR8"}]}]})";
    const std::array assets { ShadertoyAsset { "abc", ChannelSource::Texture2D },
        ShadertoyAsset { "cube", ChannelSource::Cubemap }, ShadertoyAsset { "vol", ChannelSource::Volume } };
    const auto result = importShadertoy(json, assets);
    EXPECT_TRUE(result.warnings.empty());
    EXPECT_EQ(result.project.image.channels[0].source, ChannelSource::Buffer);
    EXPECT_EQ(result.project.image.channels[0].buffer, 0);
    EXPECT_EQ(result.project.image.channels[1].assetId, "abc");
    EXPECT_EQ(result.project.image.channels[2].assetId, "cube");
    EXPECT_EQ(result.project.image.channels[3].assetId, "vol");
}
