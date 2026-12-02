#include "project/ProjectFile.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

class ProjectFileTest : public ::testing::Test {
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
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
};

TEST_F(ProjectFileTest, RoundTripAllPassesSourcesAndSamplerSettings)
{
    Project project;
    project.common = "";
    project.image.source = "invalid GLSL remains editable\n";
    for (int i = 0; i < 4; ++i) {
        project.buffers[i].emplace();
        project.buffers[i]->source = "buffer " + std::to_string(i) + "\n";
        project.buffers[i]->channels[i].source = ChannelSource::Buffer;
        project.buffers[i]->channels[i].buffer = (i + 1) % 4;
    }
    project.buffers[0]->channels[1].sampler.filter = ProjectSampler::Filter::Nearest;
    project.buffers[0]->channels[1].sampler.repeat = false;
    auto& image = project.image.channels;
    image[0].source = ChannelSource::Texture2D;
    image[0].assetId = "catalog-texture-0123";
    image[0].sampler.filter = ProjectSampler::Filter::Nearest;
    image[0].sampler.repeat = false;
    image[0].sampler.flipY = false;
    image[1].source = ChannelSource::Cubemap;
    image[1].assetPath = reinterpret_cast<const char*>(
        u8"../assets/\u0442\u0435\u043a\u0441\u0442\u0443\u0440\u0430.png");
    image[1].sampler.filter = ProjectSampler::Filter::Mipmap;
    image[2].source = ChannelSource::Buffer;
    image[2].buffer = 3;
    image[3].source = ChannelSource::Texture2D;
    image[3].assetPath = reinterpret_cast<const char*>(u8"textures/\u7eb9\u7406.png");

    const auto path = directory / "roundtrip.json";
    ASSERT_NO_THROW(saveProject(path, project));
    std::vector<std::string> warnings;
    const auto loaded = loadProject(path, warnings);
    EXPECT_EQ(loaded, project);
    EXPECT_TRUE(warnings.empty());

    auto replacement = project;
    replacement.image.source = "replacement";
    replacement.common.reset();
    replacement.buffers[1].reset();
    replacement.buffers[0]->channels[0] = {};
    ASSERT_NO_THROW(saveProject(path, replacement));
    warnings.clear();
    EXPECT_EQ(loadProject(path, warnings), replacement);
}

TEST_F(ProjectFileTest, KeyboardAndVolumeRoundTripWithWarnings)
{
    Project project;
    project.image.source = "unfinished shader";
    project.image.channels[0].source = ChannelSource::Keyboard;
    project.image.channels[1].source = ChannelSource::Volume;
    project.image.channels[1].assetId = "volume-stable-id";
    project.image.channels[1].sampler.filter = ProjectSampler::Filter::Mipmap;
    project.image.channels[1].sampler.repeat = false;
    project.image.channels[1].sampler.flipY = false;
    const auto path = directory / "inputs.json";
    ASSERT_NO_THROW(saveProject(path, project));
    std::vector<std::string> warnings;
    EXPECT_EQ(loadProject(path, warnings), project);
    EXPECT_GE(warnings.size(), 2u);
}

TEST_F(ProjectFileTest, ReadsDefaultsAndRejectsInvalidDocuments)
{
    const auto path = directory / "input.json";
    const std::string valid = R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})";
    write(path, valid);
    std::vector<std::string> warnings;
    EXPECT_NO_THROW(loadProject(path, warnings));
    write(path, R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"texture2d","asset":{"path":"../foo.png"}},null,null,null]}}})");
    const auto defaults = loadProject(path, warnings);
    EXPECT_EQ(defaults.image.channels[0].sampler.filter, ProjectSampler::Filter::Linear);
    EXPECT_TRUE(defaults.image.channels[0].sampler.repeat);
    EXPECT_TRUE(defaults.image.channels[0].sampler.flipY);
    const std::vector<std::string> invalid = {
        "{",
        R"({"format":"fragmentoy","version":2,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})",
        R"({"format":"wrong","version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":1,"channels":[null,null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"buffer","buffer":"A"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"texture2d","asset":{"path":"/tmp/image.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"unknown"},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"texture2d","asset":{"id":"first","id":"second"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"texture2d","asset":{"id":"a","path":"a.png"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"passes":{"image":{"source":"x","channels":[{"type":"keyboard","sampler":{"filter":"invalid"}},null,null,null]}}})",
        R"({"format":"fragmentoy","version":1,"version":1,"passes":{"image":{"source":"x","channels":[null,null,null,null]}}})"
    };
    for (const auto& contents : invalid) {
        SCOPED_TRACE(contents);
        write(path, contents);
        warnings.clear();
        EXPECT_ANY_THROW(loadProject(path, warnings));
    }
}

TEST_F(ProjectFileTest, FailedSavePreservesExistingDestination)
{
    const auto path = directory / "existing.json";
    write(path, "original bytes");
    Project invalid;
    invalid.image.source = "shader";
    invalid.image.channels[0].source = ChannelSource::Texture2D;
    invalid.image.channels[0].assetPath = "/tmp/absolute.png";
    EXPECT_ANY_THROW(saveProject(path, invalid));
    EXPECT_EQ(read(path), "original bytes");
}
