#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "project/ProjectFile.hpp"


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
    project::Project project;
    project.common = "";
    project.image.source = "invalid GLSL remains editable\n";
    for (int i = 0; i < 4; ++i)
    {
        project.buffers[i].emplace();
        project.buffers[i]->source = "buffer " + std::to_string(i) + "\n";
        project.buffers[i]->channels[i].source = project::ChannelSource::Buffer;
        project.buffers[i]->channels[i].buffer = (i + 1) % 4;
    }
    project.buffers[0]->channels[1].sampler.filter = project::ProjectSampler::Filter::Nearest;
    project.buffers[0]->channels[1].sampler.repeat = false;
    auto& image = project.image.channels;
    image[0].source = project::ChannelSource::Texture2D;
    image[0].assetId = "catalog-texture-0123";
    image[0].sampler.filter = project::ProjectSampler::Filter::Nearest;
    image[0].sampler.repeat = false;
    image[0].sampler.flipY = false;
    image[1].source = project::ChannelSource::Cubemap;
    image[1].assetPath =
        reinterpret_cast<const char*>(u8"../assets/\u0442\u0435\u043a\u0441\u0442\u0443\u0440\u0430.png");
    image[1].sampler.filter = project::ProjectSampler::Filter::Mipmap;
    image[2].source = project::ChannelSource::Buffer;
    image[2].buffer = 3;
    image[3].source = project::ChannelSource::Texture2D;
    image[3].assetPath = reinterpret_cast<const char*>(u8"textures/\u7eb9\u7406.png");

    const auto path = directory / "roundtrip.json";
    ASSERT_NO_THROW(project::saveProject(path, project));
    std::vector<std::string> warnings;
    const auto loaded = project::loadProject(path, warnings);
    EXPECT_EQ(loaded, project);
    EXPECT_TRUE(warnings.empty());

    auto replacement = project;
    replacement.image.source = "replacement";
    replacement.common.reset();
    replacement.buffers[1].reset();
    replacement.buffers[0]->channels[0] = {};
    ASSERT_NO_THROW(project::saveProject(path, replacement));
    warnings.clear();
    EXPECT_EQ(project::loadProject(path, warnings), replacement);
}

TEST_F(ProjectFileTest, KeyboardAndVolumeRoundTripWithWarnings)
{
    project::Project project;
    project.image.source = "unfinished shader";
    project.image.channels[0].source = project::ChannelSource::Keyboard;
    project.image.channels[1].source = project::ChannelSource::Volume;
    project.image.channels[1].assetId = "volume-stable-id";
    project.image.channels[1].sampler.filter = project::ProjectSampler::Filter::Mipmap;
    project.image.channels[1].sampler.repeat = false;
    project.image.channels[1].sampler.flipY = false;
    const auto path = directory / "inputs.json";
    ASSERT_NO_THROW(project::saveProject(path, project));
    std::vector<std::string> warnings;
    EXPECT_EQ(project::loadProject(path, warnings), project);
    EXPECT_GE(warnings.size(), 2u);
}

TEST_F(ProjectFileTest, ReadsDefaultsAndRejectsInvalidDocuments)
{
    const auto path = directory / "input.json";
    const std::string valid =
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})";
    write(path, valid);
    std::vector<std::string> warnings;
    EXPECT_NO_THROW(project::loadProject(path, warnings));
    write(path,
          R"({"format":"fragmentoy","version":1,)"
          R"("passes":{"image":{"source":"x","channels":[{"type":"texture2d",)"
          R"("asset":{"path":"../foo.png"}},null,null,null]}}})");
    const auto defaults = project::loadProject(path, warnings);
    EXPECT_EQ(defaults.image.channels[0].sampler.filter, project::ProjectSampler::Filter::Linear);
    EXPECT_TRUE(defaults.image.channels[0].sampler.repeat);
    EXPECT_TRUE(defaults.image.channels[0].sampler.flipY);
    const std::vector<std::string> invalid = {
        "{",
        R"({"format":"fragmentoy","version":3,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})",
        R"({"format":"wrong","version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":1,"channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"buffer","buffer":"A"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"texture2d",)"
        R"("asset":{"path":"/tmp/image.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"unknown"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"texture2d",)"
        R"("asset":{"id":"first","id":"second"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"texture2d",)"
        R"("asset":{"id":"a","path":"a.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,)"
        R"("passes":{"image":{"source":"x","channels":[{"type":"keyboard",)"
        R"("sampler":{"filter":"invalid"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"version":1,)"
        R"("passes":{"image":{"source":"x","channels":[null,null,null,null]}}})"
    };
    for (const auto& contents : invalid)
    {
        SCOPED_TRACE(contents);
        write(path, contents);
        warnings.clear();
        EXPECT_ANY_THROW(project::loadProject(path, warnings));
    }
}

TEST_F(ProjectFileTest, MetadataRoundTripsInVersionTwo)
{
    project::Project project;
    project.image.source = "unfinished GLSL";
    project.metadata.title =
        reinterpret_cast<const char*>(u8"\u041e\u0433\u043d\u0438 \u0433\u043e\u0440\u043e\u0434\u0430");
    project.metadata.author = reinterpret_cast<const char*>(u8"\u0410\u0432\u0442\u043e\u0440");
    project.metadata.description = reinterpret_cast<const char*>(
        u8"\u041f\u0435\u0440\u0432\u0430\u044f \u0441\u0442\u0440\u043e\u043a\u0430\nSecond line");
    project.metadata.createdDate = "2024-02-29";
    const auto path = directory / "metadata.json";
    ASSERT_NO_THROW(project::saveProject(path, project));
    EXPECT_TRUE(std::regex_search(read(path), std::regex(R"("version"\s*:\s*2\b)")));
    std::vector<std::string> warnings;
    EXPECT_EQ(project::loadProject(path, warnings), project);
    EXPECT_TRUE(warnings.empty());
}

TEST_F(ProjectFileTest, VersionOneAndMissingVersionTwoMetadataDefaultToEmpty)
{
    const auto path = directory / "old.json";
    std::vector<std::string> warnings;
    for (const int version : { 1, 2 })
    {
        write(path,
              "{\"format\":\"fragmentoy\",\"version\":" + std::to_string(version) +
                  R"(,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})");
        const auto loaded = project::loadProject(path, warnings);
        EXPECT_TRUE(loaded.metadata.title.empty());
        EXPECT_TRUE(loaded.metadata.author.empty());
        EXPECT_TRUE(loaded.metadata.description.empty());
        EXPECT_TRUE(loaded.metadata.createdDate.empty());
    }
    write(path,
          R"({"format":"fragmentoy","version":2,"metadata":{"title":"Title"},)"
          R"("passes":{"image":{"source":"x","channels":[null,null,null,null]}}})");
    const auto partial = project::loadProject(path, warnings);
    EXPECT_EQ(partial.metadata.title, "Title");
    EXPECT_TRUE(partial.metadata.author.empty());
    EXPECT_TRUE(partial.metadata.description.empty());
    EXPECT_TRUE(partial.metadata.createdDate.empty());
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
              "{\"format\":\"fragmentoy\",\"version\":2," + metadata +
                  R"(,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})");
        std::vector<std::string> warnings;
        EXPECT_ANY_THROW(project::loadProject(path, warnings));
    }
    write(path, "original bytes");
    project::Project project;
    project.metadata.createdDate = "2023-02-29";
    EXPECT_ANY_THROW(project::saveProject(path, project));
    EXPECT_EQ(read(path), "original bytes");
    project.metadata.createdDate.clear();
    project.metadata.title = "first\nsecond";
    EXPECT_ANY_THROW(project::saveProject(path, project));
    EXPECT_EQ(read(path), "original bytes");
}

TEST_F(ProjectFileTest, FailedSavePreservesExistingDestination)
{
    const auto path = directory / "existing.json";
    write(path, "original bytes");
    project::Project invalid;
    invalid.image.source = "shader";
    invalid.image.channels[0].source = project::ChannelSource::Texture2D;
    invalid.image.channels[0].assetPath = "/tmp/absolute.png";
    EXPECT_ANY_THROW(project::saveProject(path, invalid));
    EXPECT_EQ(read(path), "original bytes");
}
