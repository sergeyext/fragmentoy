#include <array>
#include <string>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "Project/ShadertoyImport.hpp"


using namespace Ftoy::Project;

TEST(ShadertoyExport, ResolvesAllCapturedBuiltInAssets)
{
    struct Expected { const char* stem; const char* id; const char* extension; ChannelSource kind; };
    const std::array expected {
        Expected { "488bd40303a2e2b9a71987e48c66ef41f5e937174bf316d3ed0e86410784b919", "XdX3zn", ".jpg", ChannelSource::Cubemap },
        Expected { "550a8cce1bf403869fde66dddf6028dd171f1852f4a704a465e1b80d23955663", "4dX3zn", ".png", ChannelSource::Cubemap },
        Expected { "585f9546c092f53ded45332b343144396c0b2d70d9965f585ebc172080d8aa58", "XsfGzn", ".jpg", ChannelSource::Cubemap },
        Expected { "793a105653fbdadabdc1325ca08675e1ce48ae5f12e37973829c87bea4be3232", "4sfGzn", ".png", ChannelSource::Cubemap },
        Expected { "cb49c003b454385aa9975733aff4571c62182ccdda480aaba9a8d250014f00ec", "XsBSR3", ".png", ChannelSource::Texture2D },
        Expected { "08b42b43ae9d3c0605da11d0eac86618ea888e62cdd9518ee8b9097488b31560", "4dXGzr", ".png", ChannelSource::Texture2D },
        Expected { "0c7bf5fe9462d5bffbd11126e82908e39be3ce56220d900f633d58fb432e56f5", "4dXGzn", ".png", ChannelSource::Texture2D },
        Expected { "0a40562379b63dfb89227e6d172f39fdce9022cba76623f1054a2c83d6c0ba5d", "4sf3Rn", ".png", ChannelSource::Texture2D },
        Expected { "fb918796edc3d2221218db0811e240e72e340350008338b0c07a52bd353666a6", "4sfGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "8de3a3924cb95bd0e95a443fff0326c869f9d4979cd1d5b6e94e2a01f5be53e9", "4dfGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "cbcbb5a6cfb55c36f8f021fbb0e3f69ac96339a39fa85cd96f2017a2192821b5", "Xsf3Rn", ".png", ChannelSource::Texture2D },
        Expected { "cd4c518bc6ef165c39d4405b347b51ba40f8d7a065ab0e8d2e4f422cbc1e8a43", "XsXGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "92d7758c402f0927011ca8d0a7e40251439fba3a1dac26f5b8b62026323501aa", "XsX3Rn", ".jpg", ChannelSource::Texture2D },
        Expected { "79520a3d3a0f4d3caa440802ef4362e99d54e12b1392973e4ea321840970a88a", "Xsf3Rr", ".jpg", ChannelSource::Texture2D },
        Expected { "3871e838723dd6b166e490664eead8ec60aedd6b8d95bc8e2fe3f882f0fd90f0", "4df3Rr", ".jpg", ChannelSource::Texture2D },
        Expected { "ad56fba948dfba9ae698198c109e71f118a54d209c0ea50d77ea546abad89c57", "4sf3Rr", ".png", ChannelSource::Texture2D },
        Expected { "3083c722c0c738cad0f468383167a0d246f91af2bfa373e9c5c094fb8c8413e0", "XdXGzn", ".png", ChannelSource::Texture2D },
        Expected { "10eb4fe0ac8a7dc348a2cc282ca5df1759ab8bf680117e4047728100969e7b43", "4dXGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "95b90082f799f48677b4f206d856ad572f1d178c676269eac6347631d4447258", "4sXGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "f735bee5b64ef98879dc618b016ecf7939a5756040c2cde21ccb15e69a6e1cfb", "Xsf3zn", ".png", ChannelSource::Texture2D },
        Expected { "52d2a8f514c4fd2d9866587f4d7b2a5bfa1a11a0e772077d7682deb8b3b517e5", "XdX3Rn", ".jpg", ChannelSource::Texture2D },
        Expected { "bd6464771e47eed832c5eb2cd85cdc0bfc697786b903bfd30f890f9d4fc36657", "4dX3Rn", ".jpg", ChannelSource::Texture2D },
        Expected { "8979352a182bde7c3c651ba2b2f4e0615de819585cc37b7175bcefbca15a6683", "XdXGzr", ".jpg", ChannelSource::Texture2D },
        Expected { "85a6d68622b36995ccb98a89bbb119edf167c914660e4450d313de049320005c", "Xdf3zn", ".png", ChannelSource::Texture2D },
        Expected { "e6e5631ce1237ae4c05b3563eda686400a401df4548d0f9fad40ecac1659c46c", "XdfGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "1f7dca9c22f324751f2a5a59c9b181dfe3b5564a04b724c657732d0bf09c99db", "XsfGRn", ".jpg", ChannelSource::Texture2D },
        Expected { "94284d43be78f00eb6b298e6d78656a1b34e2b91b34940d02f1ca8b22310e8a0", "XsX3zn", ".png", ChannelSource::Cubemap },
        Expected { "0681c014f6c88c356cf9c0394ffe015acc94ec1474924855f45d22c3e70b5785", "4sX3zn", ".png", ChannelSource::Cubemap },
        Expected { "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04", "4sfGRr", ".bin", ChannelSource::Volume },
        Expected { "aea6b99da1d53055107966b59ac5444fc8bc7b3ce2d0bbb6a4a3cbae1d97f3aa", "XdX3Rr", ".bin", ChannelSource::Volume },
    };
    for (const auto& asset : expected)
    {
        Project project;
        auto& channel = project.image.channels[0];
        channel.source = asset.kind;
        channel.assetId = asset.stem;
        const std::array catalog { ShadertoyAsset { asset.stem, asset.kind } };
        const auto result = exportShadertoy(project, catalog);
        ASSERT_TRUE(result.warnings.empty()) << asset.stem;
        const auto input = nlohmann::json::parse(result.json).at("renderpass").at(0).at("inputs").at(0);
        EXPECT_EQ(input.at("id"), asset.id);
        EXPECT_EQ(input.at("filepath"), std::string("/media/a/") + asset.stem + asset.extension);
        const auto imported = importShadertoy(result.json, catalog);
        EXPECT_TRUE(imported.warnings.empty());
        EXPECT_EQ(imported.project.image.channels[0].assetId, asset.stem);
    }
}

TEST(ShadertoyExport, ExportsCapturedVolumePassAndSamplerAnisotropy)
{
    Project project;
    project.volumeA.emplace().source = "invalid volume source";
    auto& channel = project.volumeA->channels[0];
    channel.source = ChannelSource::Texture2D;
    channel.assetId = "52d2a8f514c4fd2d9866587f4d7b2a5bfa1a11a0e772077d7682deb8b3b517e5";
    channel.sampler.anisotropy = 8;
    const std::array catalog { ShadertoyAsset { channel.assetId, ChannelSource::Texture2D } };
    const auto result = exportShadertoy(project, catalog);
    ASSERT_TRUE(result.warnings.empty());
    const auto pass = nlohmann::json::parse(result.json).at("renderpass").at(1);
    EXPECT_EQ(pass.at("type"), "volume");
    EXPECT_EQ(pass.at("outputs").at(0).at("id"), "XsX3Rr");
    EXPECT_EQ(pass.at("inputs").at(0).at("sampler").at("anisotropy"), 8);
    const auto imported = importShadertoy(result.json, catalog);
    EXPECT_TRUE(imported.warnings.empty());
    EXPECT_EQ(imported.project, project);
}

TEST(ShadertoyExport, UsesInterchangeIdsAndPreservesAuthoredSources)
{
    Project project;
    project.metadata = { "Title", "Author", "Description", "2024-02-29" };
    project.image.source = "invalid GLSL\nnot compiled";
    project.common = "invalid common";
    project.buffers[0].emplace().source = "feedback";
    project.buffers[1].emplace().source = "cross pass";
    project.buffers[0]->channels[0].source = ChannelSource::Buffer;
    project.buffers[0]->channels[0].buffer = 0;
    project.image.channels[1].source = ChannelSource::Buffer;
    project.image.channels[1].buffer = 1;
    project.image.channels[1].sampler.filter = ProjectSampler::Filter::Nearest;
    project.image.channels[1].sampler.repeat = false;
    project.image.channels[1].sampler.anisotropy = 8;
    project.image.channels[2].source = ChannelSource::Texture2D;
    project.image.channels[2].assetId = "08b42b43ae9d3c0605da11d0eac86618ea888e62cdd9518ee8b9097488b31560";
    project.image.channels[2].flipY = false;
    const std::array catalog { ShadertoyAsset { project.image.channels[2].assetId, ChannelSource::Texture2D } };
    const auto exported = exportShadertoy(project, catalog);
    ASSERT_TRUE(exported.warnings.empty());
    const auto json = nlohmann::json::parse(exported.json);
    EXPECT_EQ(json.at("ver"), "0.1");
    EXPECT_FALSE(json.contains("format"));
    const auto& image = json.at("renderpass").at(0);
    EXPECT_EQ(image.at("outputs").at(0).at("id"), "4dfGRr");
    EXPECT_EQ(image.at("inputs").at(0).at("id"), "XsXGR8");
    EXPECT_EQ(image.at("inputs").at(1).at("id"), "4dXGzr");
    EXPECT_EQ(image.at("inputs").at(1).at("filepath"), "/media/a/" + project.image.channels[2].assetId + ".png");
    EXPECT_EQ(json.at("renderpass").at(2).at("inputs").at(0).at("id"), "4dXGR8");
    const auto imported = importShadertoy(exported.json, catalog);
    EXPECT_TRUE(imported.warnings.empty());
    EXPECT_EQ(imported.project, project);
}

TEST(ShadertoyExport, SkipsUnknownAndLocalAssetsWithoutLeakingPaths)
{
    Project project;
    project.image.channels[0].source = ChannelSource::Texture2D;
    project.image.channels[0].assetPath = "secret/local.png";
    project.image.channels[1].source = ChannelSource::VolumeA;
    const auto result = exportShadertoy(project, {});
    EXPECT_EQ(result.warnings.size(), 2);
    EXPECT_EQ(result.json.find("secret/local.png"), std::string::npos);
    EXPECT_TRUE(nlohmann::json::parse(result.json).at("renderpass").at(0).at("inputs").empty());
}

TEST(ShadertoyExport, ExportsCubeAndSoundWithKnownStaticCubemap)
{
    Project project;
    project.cubeA.emplace().source = "cube invalid";
    project.sound.emplace().source = "sound invalid";
    project.image.channels[0].source = ChannelSource::CubeA;
    project.image.channels[0].sampler.repeat = false;
    project.cubeA->channels[0].source = ChannelSource::Cubemap;
    project.cubeA->channels[0].sampler.repeat = false;
    project.cubeA->channels[0].assetId = "585f9546c092f53ded45332b343144396c0b2d70d9965f585ebc172080d8aa58";
    project.image.channels[1].source = ChannelSource::Volume;
    project.image.channels[1].assetId = "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04";
    project.image.channels[1].sampler.filter = ProjectSampler::Filter::Mipmap;
    const std::array catalog { ShadertoyAsset { project.cubeA->channels[0].assetId, ChannelSource::Cubemap },
        ShadertoyAsset { project.image.channels[1].assetId, ChannelSource::Volume } };
    const auto exported = exportShadertoy(project, catalog);
    ASSERT_TRUE(exported.warnings.empty());
    const auto json = nlohmann::json::parse(exported.json);
    EXPECT_EQ(json.at("renderpass").at(0).at("inputs").at(0).at("id"), "4dX3Rr");
    EXPECT_EQ(json.at("renderpass").at(0).at("inputs").at(0).at("previewfilepath"),
        "/media/ap//media/previz/cubemap00.png");
    EXPECT_EQ(json.at("renderpass").at(0).at("inputs").at(1).at("id"), "4sfGRr");
    EXPECT_EQ(json.at("renderpass").at(0).at("inputs").at(1).at("sampler").at("filter"), "mipmap");
    EXPECT_EQ(json.at("renderpass").at(1).at("inputs").at(0).at("id"), "XsfGzn");
    EXPECT_TRUE(json.at("renderpass").at(2).at("outputs").empty());
    const auto imported = importShadertoy(exported.json, catalog);
    EXPECT_TRUE(imported.warnings.empty());
    EXPECT_EQ(imported.project, project);
}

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

TEST(ShadertoyVideo, ImportsBothContainersAndRejectsUnsupportedPaths)
{
    const std::string webm = "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17";
    const std::string ogv = "3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153";
    const std::array catalog { ShadertoyAsset { webm, ChannelSource::Video, ".webm" },
        ShadertoyAsset { ogv, ChannelSource::Video, ".ogv" } };
    auto json = nlohmann::json::parse(R"({"renderpass":[{"name":"Image","type":"image","code":"","inputs":[],"outputs":[]}]})");
    auto& inputs = json["renderpass"][0]["inputs"];
    inputs.push_back({{"channel", 0}, {"ctype", "video"}, {"src", "/media/a/" + webm + ".webm"},
        {"sampler", {{"filter", "mipmap"}, {"wrap", "clamp"}, {"vflip", "false"}, {"anisotropy", 8}}}});
    inputs.push_back({{"channel", 1}, {"type", "video"}, {"filepath", "/media/a/" + ogv + ".ogv"}});
    inputs.push_back({{"channel", 2}, {"type", "video"}, {"filepath", "https://example.com/" + webm + ".webm"}});
    inputs.push_back({{"channel", 3}, {"type", "video"}, {"filepath", "/media/a/missing.webm"}});
    const auto result = importShadertoy(json.dump(), catalog);
    EXPECT_EQ(result.project.image.channels[0].assetId, webm);
    EXPECT_EQ(result.project.image.channels[0].source, ChannelSource::Video);
    EXPECT_EQ(result.project.image.channels[0].sampler.filter, ProjectSampler::Filter::Mipmap);
    EXPECT_FALSE(result.project.image.channels[0].sampler.repeat);
    EXPECT_FALSE(result.project.image.channels[0].flipY);
    EXPECT_EQ(result.project.image.channels[0].sampler.anisotropy, 8);
    EXPECT_EQ(result.project.image.channels[1].assetId, ogv);
    EXPECT_EQ(result.project.image.channels[2].source, ChannelSource::None);
    EXPECT_EQ(result.project.image.channels[3].source, ChannelSource::None);
    EXPECT_EQ(result.warnings.size(), 2u);
    inputs[2]["filepath"] = "/media/a/" + webm + ".ogv";
    const auto mismatched = importShadertoy(json.dump(), catalog);
    EXPECT_EQ(mismatched.project.image.channels[2].source, ChannelSource::None);
    EXPECT_EQ(mismatched.warnings.size(), 2u);
}

TEST(ShadertoyVideo, ImportsObservedMp4PathsUsingBundledOggAssets)
{
    const std::array stems {
        std::string {"3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153"},
        std::string {"e81e818ac76a8983d746784b423178ee9f6cdcdf7f8e8d719341a6fe2d2ab303"},
        std::string {"35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17"},
        std::string {"c3a071ecf273428bc72fc72b2dd972671de8da420a2d4f917b75d20e1c24b34c"}};
    const std::array ids {"4df3zn", "Xdf3Rn", "XdfGRr", "4sX3Rn"};
    const std::array paths {".mp4", ".webm", ".webm", ".mp4"};
    const std::array catalog { ShadertoyAsset {stems[0], ChannelSource::Video, ".ogv"},
        ShadertoyAsset {stems[1], ChannelSource::Video, ".webm"},
        ShadertoyAsset {stems[2], ChannelSource::Video, ".webm"},
        ShadertoyAsset {stems[3], ChannelSource::Video, ".ogv"} };
    auto json = nlohmann::json::parse(R"({"renderpass":[{"name":"Image","type":"image","code":"","inputs":[],"outputs":[]}]})");
    for (std::size_t i = 0; i < stems.size(); ++i)
        json["renderpass"][0]["inputs"].push_back({{"channel", i}, {"type", "video"}, {"id", ids[i]},
            {"filepath", "/media/a/" + stems[i] + paths[i]}});
    const auto result = importShadertoy(json.dump(), catalog);
    EXPECT_TRUE(result.warnings.empty());
    for (std::size_t i = 0; i < stems.size(); ++i)
    {
        EXPECT_EQ(result.project.image.channels[i].source, ChannelSource::Video);
        EXPECT_EQ(result.project.image.channels[i].assetId, stems[i]);
    }
    json["renderpass"][0]["inputs"][0]["id"] = "wrong-id";
    const auto invalid = importShadertoy(json.dump(), catalog);
    EXPECT_EQ(invalid.project.image.channels[0].source, ChannelSource::None);
    EXPECT_EQ(invalid.project.image.channels[1].assetId, stems[1]);
}

TEST(ShadertoyVideo, ExportsVerifiedMappingsAndWarnsAboutUnknownOrLocalVideos)
{
    const std::array stems {
        std::string {"35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17"},
        std::string {"e81e818ac76a8983d746784b423178ee9f6cdcdf7f8e8d719341a6fe2d2ab303"},
        std::string {"c3a071ecf273428bc72fc72b2dd972671de8da420a2d4f917b75d20e1c24b34c"},
        std::string {"3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153"}};
    const std::array ids {"XdfGRr", "Xdf3Rn", "4sX3Rn", "4df3zn"};
    const std::array extensions {".webm", ".webm", ".ogv", ".ogv"};
    const std::array exportedExtensions {".webm", ".webm", ".mp4", ".mp4"};
    for (std::size_t i = 0; i < stems.size(); ++i)
    {
        Project project;
        auto& channel = project.image.channels[0];
        channel.source = ChannelSource::Video;
        channel.assetId = stems[i];
        channel.flipY = false;
        channel.sampler.filter = ProjectSampler::Filter::Nearest;
        channel.sampler.repeat = false;
        channel.sampler.anisotropy = 4;
        const std::array catalog {ShadertoyAsset {stems[i], ChannelSource::Video, extensions[i]}};
        const auto result = exportShadertoy(project, catalog);
        ASSERT_TRUE(result.warnings.empty());
        const auto input = nlohmann::json::parse(result.json).at("renderpass").at(0).at("inputs").at(0);
        EXPECT_EQ(input.at("id"), ids[i]);
        EXPECT_EQ(input.at("type"), "video");
        EXPECT_EQ(input.at("filepath"), "/media/a/" + stems[i] + exportedExtensions[i]);
        EXPECT_EQ(importShadertoy(result.json, catalog).project, project);
    }
    Project project;
    project.image.channels[0].source = ChannelSource::Video;
    project.image.channels[0].assetId = "unknown-video";
    project.image.channels[1].source = ChannelSource::Video;
    project.image.channels[1].assetPath = "secret/local.ogv";
    const auto result = exportShadertoy(project, {});
    ASSERT_EQ(result.warnings.size(), 2u);
    EXPECT_NE(result.warnings[0].find(project.image.channels[0].assetId), std::string::npos);
    EXPECT_EQ(result.json.find("secret/local.ogv"), std::string::npos);
    EXPECT_TRUE(nlohmann::json::parse(result.json).at("renderpass").at(0).at("inputs").empty());
}
