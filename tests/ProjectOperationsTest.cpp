#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <cxxmcp/protocol/tool.hpp>
#include "app/ProjectOperations.hpp"
#include "app/ProjectSession.hpp"
#include "project/ProjectFile.hpp"

namespace fs = std::filesystem;

TEST(ProjectOperationsTest, SaveOpenAndRejectDirtyWithoutLosingState)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-operations-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto file = dir / "test.fragmentoy.json";
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "original";
    app::saveProject(session, file);
    session.getProject().image.source = "edited";
    EXPECT_THROW(app::openProject(session, file, false), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "edited");
    EXPECT_EQ(session.getPath(), file);
    EXPECT_TRUE(session.isDirty());
    app::openProject(session, file, true);
    EXPECT_EQ(session.getProject().image.source, "original");
    EXPECT_FALSE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, FailedOperationsPreserveSession)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-operations-fail";
    fs::remove_all(dir);
    fs::create_directories(dir);
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "keep";
    EXPECT_THROW(app::saveProject(session, {}), std::runtime_error);
    EXPECT_THROW(app::saveProject(session, "relative.json"), std::runtime_error);
    EXPECT_THROW(app::openProject(session, dir / "missing", true), std::exception);
    { std::ofstream(dir / "bad") << "not json"; }
    EXPECT_THROW(app::openProject(session, dir / "bad", true), std::exception);
    EXPECT_THROW(app::saveProject(session, dir / "missing" / "file"), std::exception);
    EXPECT_EQ(session.getProject().image.source, "keep");
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveKeyboardChannelWithSdkLinked)
{
    // Exercise JSON code from both dependencies in the same executable.
    const mcp::protocol::Json sdkValue = {{"nested", {{"enabled", true}}}};
    EXPECT_TRUE(sdkValue["nested"]["enabled"].get<bool>());
    const auto path = fs::temp_directory_path() / "fragmentoy-keyboard-json-test.json";
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.channels[0].source = project::ChannelSource::Keyboard;
    EXPECT_NO_THROW(app::saveProject(session, path));
    app::openProject(session, path, false);
    EXPECT_EQ(session.getProject().image.channels[0].source, project::ChannelSource::Keyboard);
    fs::remove(path);
}

TEST(ProjectOperationsTest, SaveAsKeepsRelativeAssetTarget)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-rebase-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "new");
    { std::ofstream image(dir / "pixel.ppm", std::ios::binary); image << "P6\n1 1\n255\n"; image.write("\x12\x34\x56", 3); }
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& channel = session.getProject().image.channels[0];
    channel.source = project::ChannelSource::Texture2D;
    channel.assetPath = "pixel.ppm";
    app::saveProject(session, dir / "original.json");
    app::openProject(session, dir / "original.json", false);
    app::saveProject(session, dir / "new" / "copy.json");
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../pixel.ppm");
    app::openProject(session, dir / "new" / "copy.json", false);
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../pixel.ppm");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveWithoutPathAcceptsExistingRelativeSessionPath)
{
    const auto dir = fs::current_path() / "fragmentoy-relative-session-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto absolute = dir / "project.json";
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    app::saveProject(session, absolute);
    const auto relative = fs::relative(absolute, fs::current_path());
    session.open(relative);
    session.getProject().image.source = "updated";
    EXPECT_NO_THROW(app::saveProject(session));
    EXPECT_EQ(session.getPath(), relative);
    EXPECT_FALSE(session.isDirty());
    EXPECT_THROW(app::saveProject(session, relative), std::runtime_error);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SetShaderSourceRequiresExistingPass)
{
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    app::setShaderSource(project, "image", "new image");
    EXPECT_EQ(project.image.source, "new image");
    EXPECT_THROW(app::setShaderSource(project, "common", "bad"), std::runtime_error);
    EXPECT_THROW(app::setShaderSource(project, "bufferA", "bad"), std::runtime_error);
    EXPECT_THROW(app::setShaderSource(project, "unknown", "bad"), std::runtime_error);
    EXPECT_FALSE(project.common.has_value());
    EXPECT_FALSE(project.buffers[0].has_value());
    project.common = "common";
    project.buffers[0].emplace();
    app::setShaderSource(project, "common", "new common");
    app::setShaderSource(project, "bufferA", "new buffer");
    EXPECT_EQ(*project.common, "new common");
    EXPECT_EQ(project.buffers[0]->source, "new buffer");
}

TEST(ProjectOperationsTest, SnapshotUsesNativeFormatAndIncludesUnsavedChanges)
{
    app::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    project.image.source = "unsaved shader";
    project.metadata.title = "unsaved title";
    project.image.channels[1].source = project::ChannelSource::Keyboard;
    auto json = mcp::protocol::Json::parse(project::serializeProject(project));
    EXPECT_EQ(json["format"], "fragmentoy");
    EXPECT_EQ(json["version"], 2);
    EXPECT_EQ(json["metadata"]["title"], "unsaved title");
    EXPECT_EQ(json["passes"]["image"]["source"], "unsaved shader");
    EXPECT_EQ(json["passes"]["image"]["channels"][1]["type"], "keyboard");
    EXPECT_TRUE(session.isDirty());
}
