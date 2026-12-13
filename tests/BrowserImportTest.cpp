#include <chrono>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include "App/BrowserImport.hpp"
#include "Project/ProjectFile.hpp"


namespace fs = std::filesystem;
using namespace Ftoy::App;
static constexpr auto incoming = R"({"info":{"date":"1709164800"},"renderpass":[{"name":"Image","type":"image","code":"invalid GLSL",
    "inputs":[],"outputs":[]}]})";

class BrowserImportTest : public ::testing::Test
{
protected:
    fs::path directory;
    void SetUp() override
    {
        directory = fs::temp_directory_path() /
            ("fragmentoy-import-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ASSERT_TRUE(fs::create_directory(directory));
    }
    void TearDown() override
    {
        std::error_code error;
        fs::remove_all(directory, error);
    }
};

TEST_F(BrowserImportTest, CleanPathlessProjectsReplaceWithoutConfirmation)
{
    for (const auto scenario : { 0, 1, 2 })
    {
        ProjectSession session(FRAGMENTOY_RESOURCES);
        if (scenario == 1)
        {
            session.getProject().image.source = "changed";
            session.create();
        }
        if (scenario == 2)
        {
            const auto original = session.getProject().image.source;
            session.getProject().image.source = "changed";
            ASSERT_TRUE(session.isDirty());
            session.getProject().image.source = original;
        }
        ASSERT_TRUE(session.getPath().empty());
        ASSERT_FALSE(session.isDirty());
        BrowserImport importer(session);
        auto warnings = std::vector<std::string> {};
        ASSERT_FALSE(importer.prepare(incoming, warnings));
        ASSERT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
        EXPECT_EQ(session.getProject().image.source, "invalid GLSL");
        EXPECT_TRUE(session.getPath().empty());
        EXPECT_TRUE(session.isDirty());
        EXPECT_TRUE(importer.prepare(incoming, warnings));
        importer.cancel();
    }
}

TEST_F(BrowserImportTest, SavedProjectsReplaceAfterConversionAndDirtyProjectSavesFirst)
{
    ProjectSession session(FRAGMENTOY_RESOURCES);
    const auto path = directory / "saved.json";
    session.save(path);
    BrowserImport importer(session);
    auto warnings = std::vector<std::string> {};
    EXPECT_FALSE(importer.prepare(incoming, warnings));
    EXPECT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.isDirty());
    EXPECT_EQ(session.getProject().image.source, "invalid GLSL");
    EXPECT_EQ(session.getProject().metadata.createdDate, "2024-02-29");
    const auto importedPath = directory / "imported.json";
    session.save(importedPath);
    EXPECT_EQ(session.getPath(), importedPath);
    EXPECT_FALSE(session.isDirty());
    auto loadedWarnings = std::vector<std::string> {};
    const auto loaded = Ftoy::Project::loadProject(importedPath, loadedWarnings);
    EXPECT_EQ(loaded.image.source, "invalid GLSL");
    EXPECT_EQ(loaded.metadata.createdDate, "2024-02-29");
    session.getProject().image.source = "dirty current source";
    EXPECT_FALSE(importer.prepare(incoming, warnings));
    EXPECT_EQ(Ftoy::Project::loadProject(importedPath, loadedWarnings).image.source, "dirty current source");
    EXPECT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
    EXPECT_EQ(session.getProject().image.source, "invalid GLSL");
}

TEST_F(BrowserImportTest, UnsavedChoicesAndSaveAsResultsPreserveOrReplaceSession)
{
    for (const auto choice : { BrowserImportChoice::Cancel, BrowserImportChoice::Discard, BrowserImportChoice::Save })
    {
        for (const auto saveResult : { BrowserImportResult::Success, BrowserImportResult::Cancelled,
                                      BrowserImportResult::Error })
        {
            ProjectSession session(FRAGMENTOY_RESOURCES);
            session.getProject().image.source = "current";
            BrowserImport importer(session);
            auto warnings = std::vector<std::string> {};
            ASSERT_TRUE(importer.prepare(incoming, warnings));
            EXPECT_TRUE(importer.isPending());
            bool invoked = false;
            const auto result = importer.finish(choice, [&]
            {
                invoked = true;
                if (saveResult == BrowserImportResult::Success)
                    session.save(directory / "old.json");
                return saveResult;
            });
            EXPECT_FALSE(importer.isPending());
            EXPECT_EQ(invoked, choice == BrowserImportChoice::Save);
            const auto expected = choice == BrowserImportChoice::Cancel ? BrowserImportResult::Cancelled :
                choice == BrowserImportChoice::Discard ? BrowserImportResult::Success : saveResult;
            EXPECT_EQ(result, expected);
            EXPECT_EQ(session.getProject().image.source,
                expected == BrowserImportResult::Success ? "invalid GLSL" : "current");
            if (expected == BrowserImportResult::Success)
            {
                EXPECT_TRUE(session.getPath().empty());
                EXPECT_TRUE(session.isDirty());
            }
            fs::remove(directory / "old.json");
        }
    }
}

TEST_F(BrowserImportTest, ConversionAndSilentSaveFailureLeaveCurrentProjectUnchanged)
{
    ProjectSession session(FRAGMENTOY_RESOURCES);
    const auto subdir = directory / "saved";
    ASSERT_TRUE(fs::create_directory(subdir));
    const auto path = subdir / "project.json";
    session.save(path);
    session.getProject().image.source = "dirty current source";
    BrowserImport importer(session);
    auto warnings = std::vector<std::string> {};
    EXPECT_THROW(importer.prepare("not JSON", warnings), std::exception);
    auto loadedWarnings = std::vector<std::string> {};
    EXPECT_NE(Ftoy::Project::loadProject(path, loadedWarnings).image.source, "dirty current source");
    fs::remove_all(subdir);
    EXPECT_THROW(importer.prepare(incoming, warnings), std::exception);
    EXPECT_EQ(session.getProject().image.source, "dirty current source");
    EXPECT_EQ(session.getPath(), path);
    EXPECT_TRUE(session.isDirty());
}

TEST_F(BrowserImportTest, ImportsWithoutCreationDate)
{
    for (const auto json : { R"({"info":{},"renderpass":[{"name":"Image","type":"image","code":"x"}]})",
                             R"({"info":{"date":null},"renderpass":[{"name":"Image","type":"image","code":"x"}]})",
                             R"({"info":{"date":""},"renderpass":[{"name":"Image","type":"image","code":"x"}]})" })
    {
        ProjectSession session(FRAGMENTOY_RESOURCES);
        BrowserImport importer(session);
        auto warnings = std::vector<std::string> {};
        ASSERT_FALSE(importer.prepare(json, warnings));
        EXPECT_TRUE(warnings.empty());
        ASSERT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
        EXPECT_EQ(session.getProject().image.source, "x");
        EXPECT_TRUE(session.getProject().metadata.createdDate.empty());
    }
}

TEST_F(BrowserImportTest, RoundTripsMultipassWithWarningForUnsupportedInput)
{
    constexpr auto project = R"({"info":{"name":"Round trip","date":"1709164800"},"renderpass":[
      {"name":"Image","type":"image","code":"invalid image","inputs":[
        {"channel":0,"type":"texture","id":"4dXGR8"},
        {"channel":1,"type":"webcam"}],"outputs":[{"id":"4dfGRr"}]},
      {"name":"Buffer A","type":"buffer","code":"uncompiled buffer","inputs":[
        {"channel":2,"type":"texture","id":"4dXGR8"}],"outputs":[{"id":"4dXGR8"}]}]})";
    ProjectSession session(FRAGMENTOY_RESOURCES);
    BrowserImport importer(session);
    auto warnings = std::vector<std::string> {};
    ASSERT_FALSE(importer.prepare(project, warnings));
    ASSERT_EQ(warnings.size(), 1);
    EXPECT_NE(warnings.front().find("Image channel 1"), std::string::npos);
    ASSERT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
    EXPECT_TRUE(session.getPath().empty());
    const auto before = session.getProject();
    const auto exported = importer.exportProject();
    EXPECT_TRUE(exported.warnings.empty());
    const auto restored = Ftoy::Project::importShadertoy(exported.json, {});
    EXPECT_EQ(restored.project, before);
    EXPECT_EQ(restored.project.image.source, "invalid image");
    ASSERT_TRUE(restored.project.buffers[0]);
    EXPECT_EQ(restored.project.buffers[0]->source, "uncompiled buffer");
    EXPECT_EQ(restored.project.image.channels[0].buffer, 0);
    EXPECT_EQ(restored.project.buffers[0]->channels[2].buffer, 0);
    EXPECT_EQ(restored.project.image.channels[1].source, Ftoy::Project::ChannelSource::None);
}

TEST_F(BrowserImportTest, UsesBundledVideoCatalogForImportAndExport)
{
    constexpr auto project = R"({"info":{"date":"1709164800"},"renderpass":[{"name":"Image","type":"image","code":"",
        "inputs":[{"channel":0,"type":"video","id":"XdfGRr",
        "filepath":"/media/a/35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm",
        "sampler":{"vflip":"false","filter":"mipmap","wrap":"clamp"}}],"outputs":[]}]})";
    ProjectSession session(FRAGMENTOY_RESOURCES);
    BrowserImport importer(session);
    auto warnings = std::vector<std::string> {};
    ASSERT_FALSE(importer.prepare(project, warnings));
    EXPECT_TRUE(warnings.empty());
    ASSERT_EQ(importer.finish(BrowserImportChoice::Discard, {}), BrowserImportResult::Success);
    const auto& channel = session.getProject().image.channels[0];
    EXPECT_EQ(channel.source, Ftoy::Project::ChannelSource::Video);
    EXPECT_FALSE(channel.flipY);
    const auto exported = importer.exportProject();
    EXPECT_TRUE(exported.warnings.empty());
    EXPECT_NE(exported.json.find("XdfGRr"), std::string::npos);
    EXPECT_NE(exported.json.find(channel.assetId), std::string::npos);
}
