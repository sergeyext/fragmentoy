#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Project/ProjectFile.hpp"


namespace fs = std::filesystem;

class ProjectFileTest : public ::testing::Test
{
protected:
    fs::path directory;

    void SetUp() override
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = fs::temp_directory_path() / ("fragmentoy-project-test-" + std::to_string(stamp));
        ASSERT_TRUE(fs::create_directory(directory));
    }

    void TearDown() override
    {
        std::error_code error;
        fs::remove_all(directory, error);
    }

    void write(const fs::path& path, const std::string& data)
    {
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file.is_open());
        file << data;
        ASSERT_TRUE(file.good());
    }

    std::string read(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }
};

TEST_F(ProjectFileTest, RoundTripAllPassesSourcesAndSamplerSettings)
{
    Ftoy::Project::Project project;
    project.common = "";
    project.image.source = "invalid GLSL remains editable\n";
    for (int i = 0; i < 4; ++i)
    {
        project.buffers[i].emplace();
        project.buffers[i]->source = "buffer " + std::to_string(i) + "\n";
        project.buffers[i]->channels[i].source = Ftoy::Project::ChannelSource::Buffer;
        project.buffers[i]->channels[i].buffer = (i + 1) % 4;
    }
    project.buffers[0]->channels[1].sampler.filter = Ftoy::Project::ProjectSampler::Filter::Nearest;
    project.buffers[0]->channels[1].sampler.repeat = false;
    auto& image = project.image.channels;
    image[0].source = Ftoy::Project::ChannelSource::Texture2D;
    image[0].assetId = "catalog-texture-0123";
    image[0].sampler.filter = Ftoy::Project::ProjectSampler::Filter::Nearest;
    image[0].sampler.repeat = false;
    image[0].flipY = false;
    image[0].sampler.anisotropy = 16;
    image[1].source = Ftoy::Project::ChannelSource::Cubemap;
    image[1].assetPath =
        reinterpret_cast<const char*>(u8"../assets/\u0442\u0435\u043a\u0441\u0442\u0443\u0440\u0430.png");
    image[1].sampler.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    image[1].sampler.anisotropy = 4;
    image[2].source = Ftoy::Project::ChannelSource::Buffer;
    image[2].buffer = 3;
    image[3].source = Ftoy::Project::ChannelSource::Texture2D;
    image[3].assetPath = reinterpret_cast<const char*>(u8"textures/\u7eb9\u7406.png");

    const auto path = directory / "roundtrip.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    std::vector<std::string> warnings;
    const auto loaded = Ftoy::Project::loadProject(path, warnings);
    EXPECT_EQ(loaded, project);
    EXPECT_TRUE(warnings.empty());

    auto replacement = project;
    replacement.image.source = "replacement";
    replacement.common.reset();
    replacement.buffers[1].reset();
    replacement.buffers[0]->channels[0] = {};
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, replacement));
    warnings.clear();
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), replacement);
}

TEST_F(ProjectFileTest, KeyboardAndVolumeRoundTripWithWarnings)
{
    Ftoy::Project::Project project;
    project.image.source = "unfinished shader";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Keyboard;
    project.image.channels[1].source = Ftoy::Project::ChannelSource::Volume;
    project.image.channels[1].assetId = "volume-stable-id";
    project.image.channels[1].sampler.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    project.image.channels[1].sampler.repeat = false;
    project.image.channels[1].flipY = false;
    const auto path = directory / "inputs.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_NE(warnings[0].find("flipY"), std::string::npos);
}

TEST_F(ProjectFileTest, ReadsDefaultsAndRejectsInvalidDocuments)
{
    const auto path = directory / "input.json";
    const std::string valid =
        R"({"format":"fragmentoy","version":3,"passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]}}})";
    write(directory / "image.glsl", "x");
    write(path, valid);
    std::vector<std::string> warnings;
    EXPECT_NO_THROW(Ftoy::Project::loadProject(path, warnings));
    write(path,
          R"({"format":"fragmentoy","version":3,)"
          R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"texture2d",)"
          R"("asset":{"path":"../foo.png"}},null,null,null]}}})");
    const auto defaults = Ftoy::Project::loadProject(path, warnings);
    EXPECT_EQ(defaults.image.channels[0].sampler.filter, Ftoy::Project::ProjectSampler::Filter::Linear);
    EXPECT_TRUE(defaults.image.channels[0].sampler.repeat);
    EXPECT_TRUE(defaults.image.channels[0].flipY);
    EXPECT_EQ(defaults.image.channels[0].sampler.anisotropy, 1);
    const std::vector<std::string> invalid = {
        "{",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})",
        R"({"format":"wrong","version":3,"passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,"passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,"passes":{"image":{"sourceFile":1,"channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"buffer","buffer":"A"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"texture2d",)"
        R"("asset":{"path":"/tmp/image.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"unknown"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"texture2d",)"
        R"("asset":{"id":"first","id":"second"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"texture2d",)"
        R"("asset":{"id":"a","path":"a.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[{"type":"keyboard",)"
        R"("sampler":{"filter":"invalid"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":3,"version":3,)"
        R"("passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]}}})"
    };
    for (const auto& contents : invalid)
    {
        SCOPED_TRACE(contents);
        write(path, contents);
        warnings.clear();
        EXPECT_ANY_THROW(Ftoy::Project::loadProject(path, warnings));
    }
}

TEST_F(ProjectFileTest, MigratesOrientationAndValidatesAnisotropy)
{
    const auto path = directory / "sampler.json";
    write(directory / "image.glsl", "x");
    const auto document = [](const std::string& channel)
    {
        return R"({"format":"fragmentoy","version":3,"passes":{"image":{"sourceFile":"image.glsl","channels":[)" +
               channel + R"(,null,null,null]}}})";
    };
    std::vector<std::string> warnings;
    write(path, document(R"({"type":"texture2d","asset":{"id":"texture"},"sampler":{"flipY":false}})"));
    const auto legacy = Ftoy::Project::loadProject(path, warnings);
    EXPECT_FALSE(legacy.image.channels[0].flipY);
    EXPECT_EQ(legacy.image.channels[0].sampler.anisotropy, 1);
    write(path, document(R"({"type":"none","sampler":{"flipY":false,"anisotropy":16}})"));
    const auto migrated = Ftoy::Project::loadProject(path, warnings);
    EXPECT_FALSE(migrated.image.channels[0].flipY);
    EXPECT_EQ(migrated.image.channels[0].sampler.anisotropy, 16);
    const auto snapshot = Ftoy::Project::serializeProjectSnapshot(migrated);
    EXPECT_TRUE(std::regex_search(snapshot, std::regex(R"("anisotropy"\s*:\s*16)")));
    EXPECT_TRUE(std::regex_search(snapshot, std::regex(R"("flipY"\s*:\s*false)")));
    EXPECT_TRUE(std::regex_search(snapshot, std::regex(R"("sourceFile"\s*:\s*"image.glsl")")));
    EXPECT_TRUE(std::regex_search(snapshot, std::regex(R"("source"\s*:\s*"x")")));
    EXPECT_TRUE(std::regex_search(snapshot, std::regex(R"("version"\s*:\s*2)")));
    Ftoy::Project::saveProject(path, migrated);
    const auto saved = read(path);
    EXPECT_NE(saved.find("\"anisotropy\": 16"), std::string::npos);
    EXPECT_NE(saved.find("\"flipY\": false"), std::string::npos);
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), migrated);
    write(path, document(R"({"type":"none","flipY":false,"sampler":{"flipY":false,"anisotropy":7}})"));
    const auto matching = Ftoy::Project::loadProject(path, warnings);
    EXPECT_FALSE(matching.image.channels[0].flipY);
    EXPECT_EQ(matching.image.channels[0].sampler.anisotropy, 7);
    for (const auto& value : { "0", "17", "-1", "true", "1.5", "null", "\"2\"", "18446744073709551616" })
    {
        SCOPED_TRACE(value);
        write(path, document(std::string(R"({"type":"none","sampler":{"anisotropy":)") + value + "}}"));
        EXPECT_ANY_THROW(Ftoy::Project::loadProject(path, warnings));
    }
    write(path, document(R"({"type":"none","flipY":true,"sampler":{"flipY":false}})"));
    EXPECT_ANY_THROW(Ftoy::Project::loadProject(path, warnings));
    auto invalidProject = migrated;
    invalidProject.image.channels[0].sampler.anisotropy = 17;
    EXPECT_ANY_THROW(Ftoy::Project::saveProject(path, invalidProject));
}

TEST_F(ProjectFileTest, MetadataRoundTripsInVersionThree)
{
    Ftoy::Project::Project project;
    project.image.source = "unfinished GLSL";
    project.metadata.title =
        reinterpret_cast<const char*>(u8"\u041e\u0433\u043d\u0438 \u0433\u043e\u0440\u043e\u0434\u0430");
    project.metadata.author = reinterpret_cast<const char*>(u8"\u0410\u0432\u0442\u043e\u0440");
    project.metadata.description = reinterpret_cast<const char*>(
        u8"\u041f\u0435\u0440\u0432\u0430\u044f \u0441\u0442\u0440\u043e\u043a\u0430\nSecond line");
    project.metadata.createdDate = "2024-02-29";
    const auto path = directory / "metadata.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_TRUE(std::regex_search(read(path), std::regex(R"("version"\s*:\s*3\b)")));
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    EXPECT_TRUE(warnings.empty());
}

TEST_F(ProjectFileTest, RejectsOldVersionsAndLoadsOptionalMetadata)
{
    const auto path = directory / "project.json";
    std::vector<std::string> warnings;
    for (const int version : { 1, 2 })
    {
        write(path, "{\"format\":\"fragmentoy\",\"version\":" + std::to_string(version) +
                        R"(,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})");
        EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
    }
    write(directory / "image.glsl", "x");
    write(path, R"({"format":"fragmentoy","version":3,"metadata":{"title":"Title"},)"
                R"("passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]}}})");
    const auto loaded = Ftoy::Project::loadProject(path, warnings);
    EXPECT_EQ(loaded.metadata.title, "Title");
    EXPECT_TRUE(loaded.metadata.author.empty());
}

TEST_F(ProjectFileTest, RejectsInvalidMetadataOnLoadAndSave)
{
    const auto path = directory / "invalid-metadata.json";
    const std::vector<std::string> invalid = { R"("metadata":null)",
                                               R"("metadata":[])",
                                               R"("metadata":{"title":42})",
                                               R"("metadata":{"title":"one\ntwo"})",
                                               R"("metadata":{"author":"one\rtwo"})",
                                               R"("metadata":{"description":"before\u0000after"})",
                                               R"("metadata":{"createdDate":"2023-02-29"})",
                                               R"("metadata":{"createdDate":"2024-13-01"})",
                                               R"("metadata":{"createdDate":"2024-04-31"})",
                                               R"("metadata":{"createdDate":"2024-2-01"})",
                                               R"("metadata":{"createdDate":"2024-01-01\n"})",
                                               R"("metadata":{"unknown":"value"})" };
    for (const auto& metadata : invalid)
    {
        SCOPED_TRACE(metadata);
        write(path,
              "{\"format\":\"fragmentoy\",\"version\":3," + metadata +
                  R"(,"passes":{"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]}}})");
        write(directory / "image.glsl", "x");
        std::vector<std::string> warnings;
        EXPECT_ANY_THROW(Ftoy::Project::loadProject(path, warnings));
    }
    write(path, "original bytes");
    Ftoy::Project::Project project;
    project.metadata.createdDate = "2023-02-29";
    EXPECT_ANY_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(path), "original bytes");
    project.metadata.createdDate.clear();
    project.metadata.title = "first\nsecond";
    EXPECT_ANY_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(path), "original bytes");
}

TEST_F(ProjectFileTest, FailedSavePreservesExistingDestination)
{
    const auto path = directory / "existing.json";
    write(path, "original bytes");
    Ftoy::Project::Project invalid;
    invalid.image.source = "shader";
    invalid.image.channels[0].source = Ftoy::Project::ChannelSource::Texture2D;
    invalid.image.channels[0].assetPath = "/tmp/absolute.png";
    EXPECT_ANY_THROW(Ftoy::Project::saveProject(path, invalid));
    EXPECT_EQ(read(path), "original bytes");
}

TEST_F(ProjectFileTest, StoresSourcesInSeparateFiles)
{
    Ftoy::Project::Project project;
    project.image.source = "image source\n";
    project.common = "common source\n";
    project.buffers[0].emplace();
    project.buffers[0]->source = "buffer source\n";
    const auto path = directory / "project.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(directory / "image.glsl"), "image source\n");
    EXPECT_EQ(read(directory / "common.glsl"), "common source\n");
    EXPECT_EQ(read(directory / "buffer-a.glsl"), "buffer source\n");
    EXPECT_EQ(read(path).find("image source"), std::string::npos);
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
}

TEST_F(ProjectFileTest, CubePassRoundTripsAndRejectsInvalidReferences)
{
    Ftoy::Project::Project project;
    project.image.source = "image";
    project.cubeA.emplace();
    project.cubeA->source = "cube shader";
    project.cubeA->channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.cubeA->channels[0].sampler.anisotropy = 16;
    project.image.channels[1].source = Ftoy::Project::ChannelSource::CubeA;
    project.image.channels[1].sampler.anisotropy = 8;
    project.buffers[0].emplace();
    project.buffers[0]->channels[1].source = Ftoy::Project::ChannelSource::CubeA;
    project.cubeA->channels[1].source = Ftoy::Project::ChannelSource::Buffer;
    project.cubeA->channels[1].buffer = 0;
    project.cubeA->channels[2].source = Ftoy::Project::ChannelSource::Cubemap;
    project.cubeA->channels[2].assetId = "static-cube";
    project.cubeA->channels[3].source = Ftoy::Project::ChannelSource::Keyboard;
    const auto path = directory / "cube.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(directory / "cube-a.glsl"), "cube shader");
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    auto invalid = project;
    invalid.cubeA.reset();
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.image.channels[1].buffer = 0;
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.image.channels[1].assetId = "not-an-asset";
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.getSourceFile(Ftoy::Project::SourceId::CubeA) = invalid.getSourceFile(Ftoy::Project::SourceId::Image);
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);

    const auto document = [](const std::string& channel)
    {
        return R"({"format":"fragmentoy","version":3,"passes":{"image":{"sourceFile":"image.glsl","channels":[)" +
            channel + R"(,null,null,null]}}})";
    };
    for (const auto* channel : { R"({"type":"cubeA"})", R"({"type":"cubeA","buffer":"A"})",
                                 R"({"type":"cubeA","asset":{"id":"x"}})" })
    {
        write(path, document(channel));
        EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
    }
}

TEST_F(ProjectFileTest, SoundPassRoundTripsAndValidatesSourceAndReferences)
{
    auto project = Ftoy::Project::Project {};
    EXPECT_EQ(project.getSourceFile(Ftoy::Project::SourceId::Sound), "sound.glsl");
    project.sound.emplace();
    project.sound->source = "sound shader";
    project.cubeA.emplace();
    project.buffers[0].emplace();
    project.sound->channels[0].source = Ftoy::Project::ChannelSource::Keyboard;
    project.sound->channels[1].source = Ftoy::Project::ChannelSource::CubeA;
    project.sound->channels[2].source = Ftoy::Project::ChannelSource::Buffer;
    project.sound->channels[2].buffer = 0;
    project.sound->channels[3].source = Ftoy::Project::ChannelSource::Texture2D;
    project.sound->channels[3].assetId = "texture";
    const auto path = directory / "sound.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(directory / "sound.glsl"), "sound shader");
    auto warnings = std::vector<std::string> {};
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    auto invalid = project;
    invalid.getSourceFile(Ftoy::Project::SourceId::Sound) = invalid.getSourceFile(Ftoy::Project::SourceId::Image);
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid.getSourceFile(Ftoy::Project::SourceId::Sound) = "";
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.cubeA.reset();
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    fs::remove(directory / "sound.glsl");
    EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
}

TEST_F(ProjectFileTest, PreservesCustomSourcePathsAndReportsMissingSource)
{
    Ftoy::Project::Project project;
    project.image.source = "custom source";
    project.getSourceFile(Ftoy::Project::SourceId::Image) = "shaders/custom.glsl";
    const auto path = directory / "project.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    EXPECT_EQ(read(directory / "shaders/custom.glsl"), "custom source");
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    fs::remove(directory / "shaders/custom.glsl");
    EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
}

TEST_F(ProjectFileTest, SaveAsCopiesCustomSourcesToNewDirectory)
{
    Ftoy::Project::Project project;
    project.image.source = "original";
    project.getSourceFile(Ftoy::Project::SourceId::Image) = "shaders/image.glsl";
    const auto original = directory / "original";
    const auto copy = directory / "copy";
    fs::create_directory(original);
    fs::create_directory(copy);
    Ftoy::Project::saveProject(original / "project.json", project);
    project.image.source = "modified";
    Ftoy::Project::saveProject(copy / "project.json", project);
    EXPECT_EQ(read(original / "shaders/image.glsl"), "original");
    EXPECT_EQ(read(copy / "shaders/image.glsl"), "modified");
}

TEST_F(ProjectFileTest, LoadsGeneratedVolumeAndPreservesItInSnapshot)
{
    const auto path = directory / "volume.json";
    write(directory / "image.glsl", "image");
    write(directory / "volume-a.glsl", "volume");
    write(path, R"({"format":"fragmentoy","version":3,"passes":)"
        R"({"image":{"sourceFile":"image.glsl","channels":[{"type":"volumeA"},null,null,null]},)"
        R"("volumeA":{"sourceFile":"volume-a.glsl","channels":[{"type":"volumeA"},null,null,null]}}})");
    auto warnings = std::vector<std::string> {};
    const auto project = Ftoy::Project::loadProject(path, warnings);
    const auto snapshot = Ftoy::Project::serializeProjectSnapshot(project);
    EXPECT_NE(snapshot.find("volumeA"), std::string::npos);
    EXPECT_NE(snapshot.find("volume-a.glsl"), std::string::npos);
}

TEST_F(ProjectFileTest, GeneratedVolumeRoundTripsAndValidatesReferences)
{
    auto project = Ftoy::Project::Project {};
    project.volumeA.emplace();
    project.volumeA->source = "volume shader";
    project.volumeA->channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
    project.image.channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
    project.image.channels[1].source = Ftoy::Project::ChannelSource::Volume;
    project.image.channels[1].assetId = "static-volume";
    const auto path = directory / "project.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    auto warnings = std::vector<std::string> {};
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    auto invalid = project;
    invalid.volumeA.reset();
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.image.channels[0].assetId = "illegal";
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.image.channels[0].buffer = 0;
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
    invalid = project;
    invalid.getSourceFile(Ftoy::Project::SourceId::VolumeA) = invalid.getSourceFile(Ftoy::Project::SourceId::Image);
    EXPECT_THROW(Ftoy::Project::saveProject(path, invalid), std::runtime_error);
}

TEST_F(ProjectFileTest, GeneratedVolumeRequiresFourChannelsAndAnEnabledProducer)
{
    const auto path = directory / "project.json";
    write(directory / "image.glsl", "image");
    write(directory / "volume-a.glsl", "volume");
    auto warnings = std::vector<std::string> {};
    write(path, R"({"format":"fragmentoy","version":3,"passes":)"
        R"({"image":{"sourceFile":"image.glsl","channels":[{"type":"volumeA"},null,null,null]}}})");
    EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
    write(path, R"({"format":"fragmentoy","version":3,"passes":)"
        R"({"image":{"sourceFile":"image.glsl","channels":[null,null,null,null]},)"
        R"("volumeA":{"sourceFile":"volume-a.glsl","channels":[null]}}})");
    EXPECT_THROW(Ftoy::Project::loadProject(path, warnings), std::runtime_error);
    const auto snapshot = Ftoy::Project::serializeProjectSnapshot(Ftoy::Project::Project {});
    EXPECT_EQ(snapshot.find("volumeA"), std::string::npos);
}

TEST_F(ProjectFileTest, VideoIdentityAndSamplerRoundTrip)
{
    Ftoy::Project::Project project;
    project.image.source = "source";
    auto& a = project.image.channels[0];
    a.source = Ftoy::Project::ChannelSource::Video;
    a.assetId = "video-stem";
    a.flipY = false;
    a.sampler.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    a.sampler.repeat = false;
    a.sampler.anisotropy = 8;
    auto& b = project.image.channels[1];
    b.source = Ftoy::Project::ChannelSource::Video;
    b.assetPath = "../media/video.webm";
    const auto path = directory / "video.json";
    ASSERT_NO_THROW(Ftoy::Project::saveProject(path, project));
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(path, warnings), project);
    EXPECT_TRUE(warnings.empty());
    EXPECT_NE(read(path).find("\"video\""), std::string::npos);
    a.assetPath = "also.webm";
    EXPECT_THROW(Ftoy::Project::saveProject(directory / "invalid.json", project), std::exception);
}
