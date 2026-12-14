#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>
#include <cxxmcp/protocol/tool.hpp>
#include "App/ProjectOperations.hpp"
#include "Project/ProjectPaths.hpp"
#include "App/ProjectSession.hpp"
#include "Project/ProjectFile.hpp"

namespace fs = std::filesystem;

TEST(ProjectOperationsTest, SourceRevisionPreservesUnrelatedEditsAndSavedBaseline)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-source-revision-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto session = Ftoy::App::ProjectSession(FRAGMENTOY_RESOURCES);
    session.getProject().common = "saved common";
    session.save(dir / "project.json");
    const auto generation = session.getFileRevisionGeneration();
    ASSERT_EQ(session.getFileRevisions().size(), 3u);
    EXPECT_EQ(session.getFileRevisions()[1].contents, session.getProject().image.source);
    session.getProject().metadata.title = "local title";
    session.getProject().common = "local common";
    EXPECT_FALSE(session.hasSourceConflict(Ftoy::Project::SourceId::Image, "external image"));
    EXPECT_TRUE(session.hasSourceConflict(Ftoy::Project::SourceId::Common, "external common"));
    EXPECT_FALSE(session.hasSourceConflict(Ftoy::Project::SourceId::Common, "local common"));
    session.acceptSourceRevision(Ftoy::Project::SourceId::Image, "external image");
    EXPECT_EQ(session.getProject().image.source, "external image");
    EXPECT_EQ(session.getSavedProject().image.source, "external image");
    EXPECT_EQ(session.getProject().common, "local common");
    EXPECT_EQ(session.getProject().metadata.title, "local title");
    EXPECT_TRUE(session.isDirty());
    EXPECT_EQ(session.getFileRevisionGeneration(), generation);
    session.getProject().common.reset();
    EXPECT_TRUE(session.hasSourceConflict(Ftoy::Project::SourceId::Common, "external common"));
    session.acceptSourceRevision(Ftoy::Project::SourceId::Common, "external common");
    EXPECT_EQ(session.getProject().common, "external common");
    session.getProject().getSourceFile(Ftoy::Project::SourceId::Image) = "different.glsl";
    EXPECT_TRUE(session.hasSourceConflict(Ftoy::Project::SourceId::Image, "external image"));
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, UntitledTemplateFirstSaveAndNewAfterOpen)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-template-first-save-test";
    fs::remove_all(dir);
    const auto templateDir = dir / "resources" / "default_project";
    fs::create_directories(templateDir);
    const auto manifest = templateDir / "default.json";
    const auto shader = templateDir / "image.glsl";
    const auto manifestContent = std::string(R"({"format":"fragmentoy","version":3,"passes":{"image":)"
        R"({"sourceFile":"image.glsl","channels":[null,null,null,null]}}})");
    const auto shaderContent = std::string("fixture source\n");
    { std::ofstream(manifest) << manifestContent; }
    { std::ofstream(shader, std::ios::binary) << shaderContent; }
    Ftoy::App::ProjectSession session(dir / "resources");
    EXPECT_EQ(session.getProject().image.source, shaderContent);
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.getProject().metadata.createdDate.empty());
    EXPECT_FALSE(session.isDirty());
    EXPECT_THROW(Ftoy::App::saveProject(session, dir / "missing" / "project.json"), std::exception);
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.getProject().metadata.createdDate.empty());
    EXPECT_FALSE(session.isDirty());
    const auto path = dir / "project.json";
    Ftoy::App::saveProject(session, path);
    EXPECT_EQ(session.getPath(), path);
    EXPECT_FALSE(session.getProject().metadata.createdDate.empty());
    EXPECT_FALSE(session.isDirty());
    EXPECT_TRUE(fs::exists(path));
    std::ifstream savedShader(dir / "image.glsl");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(savedShader), {}), shaderContent);
    std::ifstream templateManifest(manifest);
    std::ifstream templateShader(shader);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(templateManifest), {}), manifestContent);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(templateShader), {}), shaderContent);
    Ftoy::App::openProject(session, path, false);
    EXPECT_EQ(session.getPath(), path);
    session.create();
    EXPECT_EQ(session.getProject().image.source, shaderContent);
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.getProject().metadata.createdDate.empty());
    EXPECT_FALSE(session.isDirty());
    savedShader.close();
    templateManifest.close();
    templateShader.close();
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, DefaultBufferSourceIsLoadedFromResource)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-buffer-resource-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "default_project");
    EXPECT_THROW(Ftoy::App::loadDefaultBufferSource(dir), std::runtime_error);
    { std::ofstream(dir / "default_project" / "default_buffer.glsl", std::ios::binary) << "first source\n"; }
    EXPECT_EQ(Ftoy::App::loadDefaultBufferSource(dir), "first source\n");
    { std::ofstream(dir / "default_project" / "default_buffer.glsl", std::ios::binary) << "changed source\n"; }
    EXPECT_EQ(Ftoy::App::loadDefaultBufferSource(dir), "changed source\n");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, DefaultSoundSourceIsLoadedWithoutEnablingThePass)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    EXPECT_FALSE(session.getProject().sound);
    const auto source = Ftoy::App::loadDefaultSoundSource(FRAGMENTOY_RESOURCES);
    EXPECT_NE(source.find("mainSound"), std::string::npos);
    EXPECT_THROW(Ftoy::App::loadDefaultSoundSource(fs::temp_directory_path() / "missing-sound-resources"),
        std::runtime_error);
}

TEST(ProjectOperationsTest, NewLoadsTemplateAndFailurePreservesSession)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-template-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "resources");
    fs::copy(fs::path(FRAGMENTOY_RESOURCES) / "default_project", dir / "resources" / "default_project",
             fs::copy_options::recursive);
    const auto templateDir = dir / "resources" / "default_project";
    Ftoy::App::ProjectSession session(dir / "resources");
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_FALSE(session.isDirty());
    EXPECT_TRUE(session.getProject().metadata.createdDate.empty());
    EXPECT_EQ(session.getProject().metadata.title, "Untitled");
    EXPECT_TRUE(session.getProject().metadata.author.empty());
    EXPECT_FALSE(session.getProject().common);
    EXPECT_FALSE(session.getProject().buffers[0]);
    { std::ofstream(templateDir / "image.glsl") << "changed template"; }
    session.getProject().metadata.title = "Previous title";
    session.getProject().metadata.author = "Previous author";
    session.create();
    EXPECT_EQ(session.getProject().image.source, "changed template");
    EXPECT_EQ(session.getProject().metadata.title, "Untitled");
    EXPECT_TRUE(session.getProject().metadata.author.empty());
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_FALSE(session.isDirty());
    const auto savedPath = dir / "saved.json";
    session.save(savedPath);
    {
        std::ifstream manifest(savedPath);
        const auto json = mcp::protocol::Json::parse(std::string(std::istreambuf_iterator<char>(manifest), {}));
        EXPECT_EQ(json["metadata"]["title"], "Untitled");
        EXPECT_EQ(json["metadata"]["author"], "");
    }
    session.getProject().image.source = "unsaved";
    const auto previous = session.getProject();
    fs::remove(templateDir / "image.glsl");
    EXPECT_THROW(session.create(), std::runtime_error);
    EXPECT_EQ(session.getProject(), previous);
    EXPECT_EQ(session.getPath(), savedPath);
    EXPECT_TRUE(session.isDirty());
    { std::ofstream(templateDir / "image.glsl") << "source"; }
    { std::ofstream(templateDir / "default.json") << "invalid"; }
    EXPECT_THROW(session.create(), std::runtime_error);
    EXPECT_EQ(session.getProject(), previous);
    EXPECT_EQ(session.getPath(), savedPath);
    EXPECT_TRUE(session.isDirty());
    // Explicit startup projects do not depend on the bundled template.
    EXPECT_NO_THROW(Ftoy::App::ProjectSession(dir / "resources", savedPath));
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, TemplateRejectsRelativeAssetsWithoutReplacingSession)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-template-asset-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "default_project");
    const auto manifest = dir / "default_project" / "default.json";
    { std::ofstream(dir / "default_project" / "image.glsl") << "source"; }
    {
        std::ofstream(manifest) << R"({"format":"fragmentoy","version":3,"passes":{"image":)"
                                  R"({"sourceFile":"image.glsl","channels":[null,null,null,null]}}})";
    }
    Ftoy::App::ProjectSession session(dir);
    session.getProject().image.source = "unsaved";
    {
        std::ofstream(manifest) << R"({"format":"fragmentoy","version":3,"passes":{"image":)"
                                  R"({"sourceFile":"image.glsl","channels":[)"
                                  R"({"type":"volume","asset":{"path":"relative.vol"}},null,null,null]}}})";
    }
    EXPECT_THROW(session.create(), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "unsaved");
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveOpenAndRejectDirtyWithoutLosingState)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-operations-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto file = dir / "test.fragmentoy.json";
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "original";
    Ftoy::App::saveProject(session, file);
    session.getProject().image.source = "edited";
    EXPECT_THROW(Ftoy::App::openProject(session, file, false), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "edited");
    EXPECT_EQ(session.getPath(), file);
    EXPECT_TRUE(session.isDirty());
    Ftoy::App::openProject(session, file, true);
    EXPECT_EQ(session.getProject().image.source, "original");
    EXPECT_FALSE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, FailedOperationsPreserveSession)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-operations-fail";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "keep";
    EXPECT_THROW(Ftoy::App::saveProject(session, {}), std::runtime_error);
    EXPECT_THROW(Ftoy::App::saveProject(session, "relative.json"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::openProject(session, dir / "missing", true), std::exception);
    { std::ofstream(dir / "bad") << "not json"; }
    EXPECT_THROW(Ftoy::App::openProject(session, dir / "bad", true), std::exception);
    EXPECT_THROW(Ftoy::App::saveProject(session, dir / "missing" / "file"), std::exception);
    EXPECT_EQ(session.getProject().image.source, "keep");
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, ReloadUsesDiskAndPreservesDirtyStateOnFailure)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-reload-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    EXPECT_THROW(Ftoy::App::reloadProject(session, false), std::runtime_error);
    session.getProject().image.source = "saved";
    session.save(dir / "project.json");
    { std::ofstream(dir / "image.glsl") << "external"; }
    Ftoy::App::reloadProject(session, false);
    EXPECT_EQ(session.getProject().image.source, "external");
    EXPECT_FALSE(session.isDirty());
    session.getProject().image.source = "unsaved";
    { std::ofstream(dir / "image.glsl") << "new external"; }
    EXPECT_THROW(Ftoy::App::reloadProject(session, false), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "unsaved");
    EXPECT_TRUE(session.isDirty());
    fs::remove(dir / "image.glsl");
    EXPECT_THROW(Ftoy::App::reloadProject(session, true), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "unsaved");
    EXPECT_EQ(session.getPath(), dir / "project.json");
    EXPECT_TRUE(session.isDirty());
    { std::ofstream(dir / "image.glsl") << "new external"; }
    Ftoy::App::reloadProject(session, true);
    EXPECT_EQ(session.getProject().image.source, "new external");
    EXPECT_FALSE(session.isDirty());
    { std::ofstream(dir / "project.json") << "invalid"; }
    EXPECT_THROW(Ftoy::App::reloadProject(session, false), std::runtime_error);
    EXPECT_EQ(session.getProject().image.source, "new external");
    EXPECT_FALSE(session.isDirty());
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveKeyboardChannelWithSdkLinked)
{
    // Exercise JSON code from both dependencies in the same executable.
    const mcp::protocol::Json sdkValue = {{"nested", {{"enabled", true}}}};
    EXPECT_TRUE(sdkValue["nested"]["enabled"].get<bool>());
    const auto path = fs::temp_directory_path() / "fragmentoy-keyboard-json-test.json";
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.channels[0].source = Ftoy::Project::ChannelSource::Keyboard;
    EXPECT_NO_THROW(Ftoy::App::saveProject(session, path));
    Ftoy::App::openProject(session, path, false);
    EXPECT_EQ(session.getProject().image.channels[0].source, Ftoy::Project::ChannelSource::Keyboard);
    fs::remove(path);
}

TEST(ProjectOperationsTest, SaveAsKeepsRelativeAssetTarget)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-rebase-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "new");
    { std::ofstream image(dir / "pixel.ppm", std::ios::binary); image << "P6\n1 1\n255\n"; image.write("\x12\x34\x56", 3); }
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& channel = session.getProject().image.channels[0];
    channel.source = Ftoy::Project::ChannelSource::Texture2D;
    channel.assetPath = "pixel.ppm";
    session.getProject().sound.emplace().channels[0] = channel;
    Ftoy::App::saveProject(session, dir / "original.json");
    Ftoy::App::openProject(session, dir / "original.json", false);
    Ftoy::App::saveProject(session, dir / "new" / "copy.json");
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../pixel.ppm");
    ASSERT_TRUE(session.getProject().sound);
    EXPECT_EQ(session.getProject().sound->channels[0].assetPath, "../pixel.ppm");
    ASSERT_TRUE(session.prepareRenderProject().sound);
    EXPECT_EQ(session.prepareRenderProject().sound->channels[0].width, 1);
    Ftoy::App::openProject(session, dir / "new" / "copy.json", false);
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../pixel.ppm");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveAsIsolatesAllSourcesAndPreservesOriginal)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-as-isolation";
    fs::remove_all(dir);
    fs::create_directories(dir / "custom");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    project.image.source = "original image";
    project.common = "original common";
    project.cubeA.emplace();
    project.cubeA->source = "original cube";
    project.volumeA.emplace();
    project.volumeA->source = "original volume";
    project.sound.emplace();
    project.sound->source = "original sound";
    project.getSourceFile(Ftoy::Project::SourceId::Image) = "custom/../custom/image.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::Common) = "custom/common.glsl";
    for (std::size_t i = 0; i < project.buffers.size(); ++i)
    {
        project.buffers[i].emplace();
        project.buffers[i]->source = "original buffer " + std::to_string(i);
    }
    const auto original = dir / "original.json";
    const auto copy = dir / "copy.json";
    session.save(original);
    const auto before = session.getProject();
    const auto readBytes = [](const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const auto manifestBytes = readBytes(original);
    std::array<std::string, Ftoy::Project::sourceCount> sourceBytes;
    for (std::size_t i = 0; i < sourceBytes.size(); ++i)
        sourceBytes[i] = readBytes(dir / before.sourceFiles[i]);
    session.getProject().image.source = "copy image";
    session.save(copy);
    session.getProject().common = "copy common";
    session.save(copy);
    std::vector<std::string> warnings;
    const auto loadedOriginal = Ftoy::Project::loadProject(original, warnings);
    const auto loadedCopy = Ftoy::Project::loadProject(copy, warnings);
    EXPECT_EQ(loadedOriginal, before);
    EXPECT_EQ(loadedCopy.image.source, "copy image");
    ASSERT_TRUE(loadedCopy.common);
    EXPECT_EQ(*loadedCopy.common, "copy common");
    for (std::size_t i = 0; i < before.sourceFiles.size(); ++i)
    {
        EXPECT_NE(fs::weakly_canonical(original.parent_path() / before.sourceFiles[i]),
                  fs::weakly_canonical(copy.parent_path() / loadedCopy.sourceFiles[i]));
        EXPECT_EQ(readBytes(dir / before.sourceFiles[i]), sourceBytes[i]);
    }
    EXPECT_EQ(readBytes(original), manifestBytes);
    fs::create_directories(dir / "another");
    session.save(dir / "another" / "third.json");
    session.getProject().image.source = "third image";
    session.save(dir / "another" / "third.json");
    EXPECT_EQ(Ftoy::Project::loadProject(copy, warnings).image.source, "copy image");
    EXPECT_EQ(Ftoy::Project::loadProject(original, warnings), before);
    EXPECT_EQ(Ftoy::Project::loadProject(dir / "another" / "third.json", warnings).image.source, "third image");
    EXPECT_EQ(readBytes(original), manifestBytes);
    for (std::size_t i = 0; i < sourceBytes.size(); ++i)
        EXPECT_EQ(readBytes(dir / before.sourceFiles[i]), sourceBytes[i]);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveAsCollisionIsRejectedBeforeWriting)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-as-collision";
    fs::remove_all(dir);
    fs::create_directories(dir / "copy.json.sources");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "original";
    session.save(dir / "original.json");
    session.getProject().image.source = "edited";
    { std::ofstream(dir / "copy.json.sources" / "image.glsl") << "unrelated"; }
    EXPECT_THROW(session.save(dir / "copy.json"), std::runtime_error);
    EXPECT_EQ(session.getPath(), dir / "original.json");
    EXPECT_TRUE(session.isDirty());
    EXPECT_EQ(session.getProject().image.source, "edited");
    EXPECT_FALSE(fs::exists(dir / "copy.json"));
    std::ifstream file(dir / "copy.json.sources" / "image.glsl");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), "unrelated");
    file.close();
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveAsRejectsExistingSoundSource)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-as-sound-collision";
    fs::remove_all(dir);
    fs::create_directories(dir / "copy.json.sources");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().sound.emplace().source = "sound";
    session.save(dir / "original.json");
    { std::ofstream(dir / "copy.json.sources" / "sound.glsl") << "unrelated"; }
    EXPECT_THROW(session.save(dir / "copy.json"), std::runtime_error);
    EXPECT_FALSE(fs::exists(dir / "copy.json"));
    std::ifstream file(dir / "copy.json.sources" / "sound.glsl");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), "unrelated");
    file.close();
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, RemovingPassesClearsSoundReferences)
{
    auto project = Ftoy::Project::Project {};
    project.sound.emplace();
    project.buffers[0].emplace();
    project.cubeA.emplace();
    project.sound->channels[0].source = Ftoy::Project::ChannelSource::Buffer;
    project.sound->channels[0].buffer = 0;
    project.sound->channels[1].source = Ftoy::Project::ChannelSource::CubeA;
    Ftoy::App::removeBuffer(project, 0);
    Ftoy::App::removeCubeA(project);
    EXPECT_EQ(project.sound->channels[0].source, Ftoy::Project::ChannelSource::None);
    EXPECT_EQ(project.sound->channels[1].source, Ftoy::Project::ChannelSource::None);
}

TEST(ProjectOperationsTest, SoundPassCommandsUseDefaultAndExistingChannels)
{
    auto project = Ftoy::Project::Project {};
    Ftoy::App::addPass(project, "sound", "buffer", "cube", "sound default");
    ASSERT_TRUE(project.sound);
    EXPECT_EQ(project.sound->source, "sound default");
    EXPECT_EQ(Ftoy::App::setShaderSource(project, "sound", "edited"), Ftoy::Project::SourceId::Sound);
    EXPECT_EQ(Ftoy::App::getChannel(project, "sound", 3).source, Ftoy::Project::ChannelSource::None);
    EXPECT_EQ(Ftoy::App::listPasses(project), (std::vector<std::string> { "sound", "image" }));
    EXPECT_THROW(Ftoy::App::addPass(project, "sound", "", "", ""), std::runtime_error);
    Ftoy::App::removePass(project, "sound");
    EXPECT_FALSE(project.sound);
    EXPECT_THROW(Ftoy::App::getChannel(project, "sound", 0), std::runtime_error);
}

TEST(ProjectOperationsTest, SaveAsRejectsConflictingDirectoryAndSaveAcceptsPathAlias)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-as-parent";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.save(dir / "original.json");
    session.getProject().image.source = "updated";
    EXPECT_NO_THROW(session.save(dir / "." / "original.json"));
    { std::ofstream(dir / "copy.json.sources") << "occupied"; }
    session.getProject().image.source = "unsaved";
    EXPECT_THROW(session.save(dir / "copy.json"), std::runtime_error);
    EXPECT_TRUE(session.isDirty());
    EXPECT_FALSE(fs::exists(dir / "copy.json"));
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(dir / "original.json", warnings).image.source, "updated");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveAsRejectsSymlinkedSourceDirectory)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-as-symlink";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.getProject().image.source = "original";
    session.save(dir / "original.json");
    std::error_code error;
    fs::create_directory_symlink(dir, dir / "copy.json.sources", error);
    if (error)
    {
        fs::remove_all(dir);
        GTEST_SKIP() << "Directory symlinks unavailable: " << error.message();
    }
    session.getProject().image.source = "edited";
    EXPECT_THROW(session.save(dir / "copy.json"), std::runtime_error);
    EXPECT_TRUE(session.isDirty());
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(dir / "original.json", warnings).image.source, "original");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SavingThroughManifestSymlinkUsesCurrentProjectDirectory)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-save-manifest-symlink";
    fs::remove_all(dir);
    fs::create_directories(dir / "alias");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.save(dir / "original.json");
    { std::ofstream(dir / "alias" / "image.glsl") << "unrelated"; }
    std::error_code error;
    fs::create_symlink(dir / "original.json", dir / "alias" / "link.json", error);
    if (error)
    {
        fs::remove_all(dir);
        GTEST_SKIP() << "Symlinks unavailable: " << error.message();
    }
    session.getProject().image.source = "updated";
    session.save(dir / "alias" / "link.json");
    EXPECT_EQ(session.getPath(), dir / "original.json");
    EXPECT_TRUE(fs::is_symlink(dir / "alias" / "link.json"));
    std::ifstream file(dir / "alias" / "image.glsl");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), "unrelated");
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(dir / "original.json", warnings).image.source, "updated");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SaveWithoutPathAcceptsExistingRelativeSessionPath)
{
    const auto dir = fs::current_path() / "fragmentoy-relative-session-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto absolute = dir / "project.json";
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    Ftoy::App::saveProject(session, absolute);
    const auto relative = fs::relative(absolute, fs::current_path());
    session.open(relative);
    session.getProject().image.source = "updated";
    EXPECT_NO_THROW(Ftoy::App::saveProject(session));
    EXPECT_EQ(session.getPath(), relative);
    EXPECT_FALSE(session.isDirty());
    EXPECT_THROW(Ftoy::App::saveProject(session, relative), std::runtime_error);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SetShaderSourceRequiresExistingPass)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    Ftoy::App::setShaderSource(project, "image", "new image");
    EXPECT_EQ(project.image.source, "new image");
    EXPECT_THROW(Ftoy::App::setShaderSource(project, "common", "bad"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::setShaderSource(project, "bufferA", "bad"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::setShaderSource(project, "cubeA", "bad"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::setShaderSource(project, "unknown", "bad"), std::runtime_error);
    EXPECT_FALSE(project.common.has_value());
    EXPECT_FALSE(project.buffers[0].has_value());
    EXPECT_FALSE(project.cubeA);
    project.common = "common";
    project.buffers[0].emplace();
    Ftoy::App::setShaderSource(project, "common", "new common");
    Ftoy::App::setShaderSource(project, "bufferA", "new buffer");
    EXPECT_EQ(*project.common, "new common");
    EXPECT_EQ(project.buffers[0]->source, "new buffer");
    project.cubeA.emplace();
    EXPECT_EQ(Ftoy::App::setShaderSource(project, "cubeA", "new cube"), Ftoy::Project::SourceId::CubeA);
    EXPECT_EQ(project.cubeA->source, "new cube");
    EXPECT_THROW(Ftoy::App::setShaderSource(project, "sound", "bad"), std::runtime_error);
    EXPECT_TRUE(session.isDirty());
}

TEST(ProjectOperationsTest, SnapshotIncludesUnsavedSourcesAndTheirPaths)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    project.image.source = "unsaved shader";
    project.metadata.title = "unsaved title";
    project.image.channels[1].source = Ftoy::Project::ChannelSource::Keyboard;
    project.getSourceFile(Ftoy::Project::SourceId::Image) = "custom/image.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::Common) = "custom/common.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::BufferC) = "custom/buffer-c.glsl";
    project.common = "unsaved common";
    project.buffers[2].emplace();
    project.buffers[2]->source = "unsaved buffer";
    project.sound.emplace().source = "unsaved sound";
    project.sound->channels[3].source = Ftoy::Project::ChannelSource::Keyboard;
    auto json = mcp::protocol::Json::parse(Ftoy::Project::serializeProjectSnapshot(project));
    EXPECT_EQ(json["format"], "fragmentoy");
    EXPECT_EQ(json["version"], 2);
    EXPECT_EQ(json["metadata"]["title"], "unsaved title");
    EXPECT_EQ(json["passes"]["image"]["source"], "unsaved shader");
    EXPECT_EQ(json["passes"]["sound"]["source"], "unsaved sound");
    EXPECT_EQ(json["passes"]["sound"]["sourceFile"], "sound.glsl");
    EXPECT_EQ(json["passes"]["sound"]["channels"][3]["type"], "keyboard");
    EXPECT_EQ(json["passes"]["image"]["sourceFile"], "custom/image.glsl");
    EXPECT_EQ(json["passes"]["common"]["source"], "unsaved common");
    EXPECT_EQ(json["passes"]["common"]["sourceFile"], "custom/common.glsl");
    EXPECT_EQ(json["passes"]["bufferC"]["source"], "unsaved buffer");
    EXPECT_EQ(json["passes"]["bufferC"]["sourceFile"], "custom/buffer-c.glsl");
    EXPECT_FALSE(json["passes"].contains("bufferA"));
    EXPECT_FALSE(json["passes"].contains("bufferB"));
    EXPECT_FALSE(json["passes"].contains("bufferD"));
    EXPECT_FALSE(json["passes"].contains("cubeA"));
    EXPECT_EQ(json["passes"]["image"]["channels"][1]["type"], "keyboard");
    EXPECT_TRUE(session.isDirty());
    project.cubeA.emplace();
    project.cubeA->source = "unsaved cube";
    project.cubeA->channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.cubeA->channels[0].sampler.anisotropy = 16;
    project.image.channels[2].source = Ftoy::Project::ChannelSource::CubeA;
    project.image.channels[2].sampler.anisotropy = 8;
    project.getSourceFile(Ftoy::Project::SourceId::CubeA) = "custom/cube-a.glsl";
    json = mcp::protocol::Json::parse(Ftoy::Project::serializeProjectSnapshot(project));
    EXPECT_EQ(json["version"], 2);
    EXPECT_EQ(json["passes"]["cubeA"]["source"], "unsaved cube");
    EXPECT_EQ(json["passes"]["cubeA"]["sourceFile"], "custom/cube-a.glsl");
    EXPECT_EQ(json["passes"]["cubeA"]["channels"].size(), 4u);
    EXPECT_EQ(json["passes"]["cubeA"]["channels"][0]["type"], "cubeA");
    EXPECT_EQ(json["passes"]["cubeA"]["channels"][0]["sampler"]["anisotropy"], 16);
    EXPECT_EQ(json["passes"]["image"]["channels"][2]["type"], "cubeA");
    EXPECT_EQ(json["passes"]["image"]["channels"][2]["sampler"]["anisotropy"], 8);
}

TEST(ProjectOperationsTest, CubeSamplerApplicabilityMatchesChannelPickerControls)
{
    const auto applicable = Ftoy::App::samplerApplicability(Ftoy::Project::ChannelSource::CubeA);
    EXPECT_TRUE(applicable.filter);
    EXPECT_FALSE(applicable.repeat);
    EXPECT_TRUE(applicable.anisotropy);
}

TEST(ProjectOperationsTest, SnapshotShowsPlannedAndSavedSourcePaths)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-snapshot-paths";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto snapshot = [&] { return mcp::protocol::Json::parse(Ftoy::Project::serializeProjectSnapshot(session.getProject())); };
    EXPECT_EQ(snapshot()["passes"]["image"]["sourceFile"], "image.glsl");
    session.getProject().getSourceFile(Ftoy::Project::SourceId::Image) = "custom/source.glsl";
    session.save(dir / "original.json");
    EXPECT_EQ(snapshot()["passes"]["image"]["sourceFile"], "custom/source.glsl");
    session.save(dir / "copy.json");
    EXPECT_EQ(snapshot()["passes"]["image"]["sourceFile"], "copy.json.sources/image.glsl");
    session.getProject().image.source = "unsaved after copy";
    EXPECT_EQ(snapshot()["passes"]["image"]["source"], "unsaved after copy");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, VolumeBindingsRoundTripAndRejectBrokenAssets)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-volume-session-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    project.image.channels[0].source = Ftoy::Project::ChannelSource::Volume;
    project.image.channels[0].assetId = "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04";
    project.image.channels[0].sampler.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    project.image.channels[0].sampler.repeat = false;
    project.image.channels[0].sampler.anisotropy = 8;
    project.buffers[0].emplace();
    project.buffers[0]->channels[1].source = Ftoy::Project::ChannelSource::Volume;
    project.buffers[0]->channels[1].assetId = "aea6b99da1d53055107966b59ac5444fc8bc7b3ce2d0bbb6a4a3cbae1d97f3aa";
    const auto path = dir / "project.json";
    session.save(path);
    const auto saved = session.getProject();
    session.open(path);
    EXPECT_EQ(session.getProject(), saved);
    const auto render = session.prepareRenderProject();
    EXPECT_EQ(render.image.channels[0].kind, Ftoy::Render::StaticMediaKind::Volume);
    EXPECT_EQ(render.image.channels[0].depth, 32);
    EXPECT_EQ(render.image.channels[0].format.channels, 1);
    EXPECT_EQ(render.image.channels[0].filter, Ftoy::Render::ImageChannel::Filter::Mipmap);
    EXPECT_FALSE(render.image.channels[0].repeat);
    EXPECT_EQ(render.image.channels[0].anisotropy, 8);
    ASSERT_TRUE(render.buffers[0]);
    EXPECT_EQ(render.buffers[0]->channels[1].kind, Ftoy::Render::StaticMediaKind::Volume);
    EXPECT_EQ(render.buffers[0]->channels[1].format.channels, 4);
    EXPECT_EQ(render.buffers[0]->channels[1].anisotropy, 1);
    auto broken = saved;
    broken.image.channels[0].assetId = "missing";
    Ftoy::Project::saveProject(dir / "missing.json", broken);
    EXPECT_THROW(session.open(dir / "missing.json"), std::runtime_error);
    EXPECT_EQ(session.getProject(), saved);
    EXPECT_EQ(session.getPath(), path);
    broken.image.channels[0].assetId.clear();
    broken.image.channels[0].assetPath = "bad.bin";
    { std::ofstream(dir / "bad.bin", std::ios::binary) << "bad"; }
    Ftoy::Project::saveProject(dir / "bad.json", broken);
    EXPECT_THROW(session.open(dir / "bad.json"), std::runtime_error);
    EXPECT_EQ(session.getProject(), saved);
    EXPECT_EQ(session.getPath(), path);
    fs::copy_file(fs::path(FRAGMENTOY_RESOURCES) / "volumes" /
        "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04.bin", dir / "relative.bin");
    broken.image.channels[0].assetPath = "relative.bin";
    Ftoy::Project::saveProject(dir / "relative.json", broken);
    session.open(dir / "relative.json");
    EXPECT_EQ(session.prepareRenderProject().image.channels[0].depth, 32);
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "relative.bin");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SamplerAndOrientationPreferencesParticipateInDirtyState)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& channel = session.getProject().image.channels[0];
    EXPECT_FALSE(session.isDirty());
    channel.sampler.anisotropy = 5;
    EXPECT_TRUE(session.isDirty());
    channel.sampler.anisotropy = 1;
    EXPECT_FALSE(session.isDirty());
    channel.flipY = false;
    EXPECT_TRUE(session.isDirty());
    channel.flipY = true;
    EXPECT_FALSE(session.isDirty());
}

TEST(ProjectOperationsTest, CubePassRebasesAssetsAndProducesDistinctRenderInputs)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-cube-session-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "original");
    fs::create_directories(dir / "copy");
    fs::copy_file(fs::path(FRAGMENTOY_RESOURCES) / "volumes" /
        "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04.bin", dir / "original" / "volume.bin");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    EXPECT_FALSE(session.isDirty());
    project.cubeA.emplace();
    project.cubeA->source = "cube shader";
    project.cubeA->channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.cubeA->channels[1].source = Ftoy::Project::ChannelSource::Volume;
    project.cubeA->channels[1].assetPath = "volume.bin";
    project.image.channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.image.channels[0].sampler.anisotropy = 8;
    EXPECT_TRUE(session.isDirty());
    session.save(dir / "original" / "project.json");
    EXPECT_FALSE(session.isDirty());
    session.open(dir / "original" / "project.json");
    const auto render = session.prepareRenderProject();
    ASSERT_TRUE(render.cubeA);
    EXPECT_TRUE(render.image.channels[0].cubeA);
    EXPECT_EQ(render.image.channels[0].anisotropy, 8);
    EXPECT_TRUE(render.cubeA->channels[0].cubeA);
    EXPECT_EQ(render.cubeA->channels[1].kind, Ftoy::Render::StaticMediaKind::Volume);
    EXPECT_GT(render.cubeA->channels[1].depth, 1);
    session.save(dir / "copy" / "project.json");
    EXPECT_EQ(session.getProject().getSourceFile(Ftoy::Project::SourceId::CubeA), "project.json.sources/cube-a.glsl");
    EXPECT_EQ(session.getProject().cubeA->channels[1].assetPath, "../original/volume.bin");
    EXPECT_TRUE(fs::exists(dir / "copy" / "project.json.sources" / "cube-a.glsl"));
    session.open(dir / "copy" / "project.json");
    EXPECT_EQ(session.getProject().cubeA->source, "cube shader");
    EXPECT_EQ(session.prepareRenderProject().cubeA->channels[1].kind, Ftoy::Render::StaticMediaKind::Volume);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, RemovingPassesClearsReferencesAndRetainsSampler)
{
    Ftoy::Project::Project project;
    project.buffers[0].emplace();
    project.cubeA.emplace();
    project.image.channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.image.channels[0].sampler.anisotropy = 8;
    project.buffers[0]->channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    project.cubeA->channels[0].source = Ftoy::Project::ChannelSource::Buffer;
    project.cubeA->channels[0].buffer = 0;
    project.cubeA->channels[0].sampler.repeat = false;
    Ftoy::App::removeBuffer(project, 0);
    EXPECT_EQ(project.cubeA->channels[0].source, Ftoy::Project::ChannelSource::None);
    EXPECT_FALSE(project.cubeA->channels[0].sampler.repeat);
    project.buffers[0].emplace();
    project.buffers[0]->channels[0].source = Ftoy::Project::ChannelSource::CubeA;
    Ftoy::App::removeCubeA(project);
    EXPECT_FALSE(project.cubeA);
    EXPECT_EQ(project.image.channels[0].source, Ftoy::Project::ChannelSource::None);
    EXPECT_EQ(project.image.channels[0].sampler.anisotropy, 8);
    EXPECT_EQ(project.buffers[0]->channels[0].source, Ftoy::Project::ChannelSource::None);
    const auto dir = fs::temp_directory_path() / "fragmentoy-removed-cube-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::Project::saveProject(dir / "project.json", project);
    std::vector<std::string> warnings;
    EXPECT_EQ(Ftoy::Project::loadProject(dir / "project.json", warnings), project);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, DefaultCubeSourceIsLoadedFromResource)
{
    const auto source = Ftoy::App::loadDefaultCubeSource(FRAGMENTOY_RESOURCES);
    std::ifstream file(fs::path(FRAGMENTOY_RESOURCES) / "default_project" / "cube-a.glsl", std::ios::binary);
    ASSERT_TRUE(file);
    EXPECT_EQ(source, std::string(std::istreambuf_iterator<char>(file), {}));
    EXPECT_NE(source.find("mainCubemap"), std::string::npos);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    EXPECT_FALSE(session.getProject().cubeA);
}

TEST(ProjectOperationsTest, SharedPassAndChannelOperationsAreAtomic)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    EXPECT_EQ(Ftoy::App::listPasses(session.getProject()), (std::vector<std::string>{"image"}));
    Ftoy::App::addPass(session.getProject(), "bufferA", "buffer", "cube");
    Ftoy::App::addPass(session.getProject(), "cubeA", "buffer", "cube");
    EXPECT_EQ(Ftoy::App::listPasses(session.getProject()),
        (std::vector<std::string>{"bufferA", "cubeA", "image"}));
    Ftoy::App::ChannelPatch patch;
    patch.source = Ftoy::App::ChannelSourceValue{Ftoy::Project::ChannelSource::Buffer, {}, {}, 0};
    patch.repeat = false;
    patch.anisotropy = 8;
    EXPECT_TRUE(session.updateChannel("cubeA", 0, patch));
    EXPECT_FALSE(session.updateChannel("cubeA", 0, patch));
    patch.source = Ftoy::App::ChannelSourceValue{Ftoy::Project::ChannelSource::CubeA, {}, {}, -1};
    EXPECT_THROW(session.updateChannel("cubeA", 0, patch), std::runtime_error);
    EXPECT_EQ(session.getProject().cubeA->channels[0].source, Ftoy::Project::ChannelSource::Buffer);
    Ftoy::App::removePass(session.getProject(), "bufferA");
    EXPECT_EQ(session.getProject().cubeA->channels[0].source, Ftoy::Project::ChannelSource::None);
    EXPECT_EQ(session.getProject().cubeA->channels[0].sampler.anisotropy, 8);
}

TEST(ProjectOperationsTest, SharedOperationsValidateBeforeMutationAndPreservePreferences)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    EXPECT_THROW(Ftoy::App::addPass(project, "image", "b", "c"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::removePass(project, "image"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::removePass(project, "cubeA"), std::runtime_error);
    EXPECT_THROW(Ftoy::App::getChannel(project, "common", 0), std::runtime_error);
    EXPECT_THROW(Ftoy::App::getChannel(project, "image", 4), std::runtime_error);
    Ftoy::App::addPass(project, "bufferA", "buffer-default", "cube-default");
    Ftoy::App::addPass(project, "bufferB", "buffer-default", "cube-default");
    Ftoy::App::addPass(project, "cubeA", "buffer-default", "cube-default");
    EXPECT_EQ(project.buffers[0]->source, "buffer-default");
    EXPECT_EQ(project.cubeA->source, "cube-default");
    EXPECT_THROW(Ftoy::App::addPass(project, "bufferA", "", ""), std::runtime_error);
    Ftoy::App::ChannelPatch patch;
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Buffer, {}, {}, 1};
    patch.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    patch.repeat = false;
    patch.anisotropy = 16;
    EXPECT_TRUE(session.updateChannel("bufferA", 0, patch));
    const auto before = project;
    const auto count = session.getAssets().size();
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, "bad-id", {}, -1};
    EXPECT_THROW(session.updateChannel("bufferA", 0, patch), std::runtime_error);
    EXPECT_EQ(project, before);
    EXPECT_EQ(session.getAssets().size(), count);
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, {}, "missing.png", -1};
    EXPECT_THROW(session.updateChannel("bufferA", 0, patch), std::runtime_error);
    EXPECT_EQ(project, before);
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::CubeA, {}, {}, -1};
    EXPECT_THROW(session.updateChannel("bufferA", 0, patch), std::runtime_error);
    EXPECT_EQ(project, before);
    Ftoy::App::ChannelPatch clear;
    clear.source = Ftoy::App::ChannelSourceValue {};
    EXPECT_TRUE(session.updateChannel("bufferA", 0, clear));
    EXPECT_FALSE(session.updateChannel("bufferA", 0, clear));
    EXPECT_EQ(project.buffers[0]->channels[0].sampler.anisotropy, 16);
    EXPECT_FALSE(project.buffers[0]->channels[0].sampler.repeat);
    Ftoy::App::ChannelPatch invalid;
    invalid.anisotropy = 17;
    EXPECT_THROW(session.updateChannel("bufferA", 0, invalid), std::runtime_error);
    EXPECT_THROW(session.updateChannel("bufferA", 0, {}), std::runtime_error);
    const auto generation = session.prepareRenderProject().bufferGenerations[1];
    session.removePass("bufferB");
    EXPECT_EQ(session.prepareRenderProject().bufferGenerations[1], generation + 1);
    EXPECT_THROW(session.removePass("bufferB"), std::runtime_error);
    EXPECT_EQ(session.prepareRenderProject().bufferGenerations[1], generation + 1);
}

TEST(ProjectOperationsTest, SharedChannelAssetsAndPartialUpdates)
{
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    Ftoy::App::addPass(project, "bufferA", "b", "c");
    Ftoy::App::addPass(project, "cubeA", "b", "c");
    for (const auto source : {Ftoy::Project::ChannelSource::Texture2D, Ftoy::Project::ChannelSource::Cubemap,
                              Ftoy::Project::ChannelSource::Volume})
    {
        const auto kind = source == Ftoy::Project::ChannelSource::Texture2D ? Ftoy::Render::StaticMediaKind::Texture2D :
            source == Ftoy::Project::ChannelSource::Cubemap ? Ftoy::Render::StaticMediaKind::Cubemap : Ftoy::Render::StaticMediaKind::Volume;
        const auto catalog = session.getCatalog();
        const auto asset = std::ranges::find_if(catalog, [kind](const auto& item) { return item.kind == kind; });
        ASSERT_NE(asset, catalog.end());
        Ftoy::App::ChannelPatch patch;
        patch.source = Ftoy::App::ChannelSourceValue {source, Ftoy::Project::pathUtf8(asset->path.stem()), {}, -1};
        patch.filter = Ftoy::Project::ProjectSampler::Filter::Nearest;
        patch.anisotropy = 4;
        EXPECT_TRUE(session.updateChannel("image", 0, patch));
        EXPECT_FALSE(session.updateChannel("image", 0, patch));
        EXPECT_EQ(project.image.channels[0].source, source);
    }
    const auto before = project;
    const auto count = session.getAssets().size();
    Ftoy::App::ChannelPatch invalid;
    const auto volume = std::ranges::find_if(session.getCatalog(), [](const auto& item)
        { return item.kind == Ftoy::Render::StaticMediaKind::Volume; });
    ASSERT_NE(volume, session.getCatalog().end());
    invalid.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Cubemap,
        Ftoy::Project::pathUtf8(volume->path.stem()), {}, -1};
    EXPECT_THROW(session.updateChannel("image", 0, invalid), std::runtime_error);
    invalid.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, "id", "also.png", -1};
    EXPECT_THROW(session.updateChannel("image", 0, invalid), std::runtime_error);
    invalid.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Keyboard, "id", {}, -1};
    EXPECT_THROW(session.updateChannel("image", 0, invalid), std::runtime_error);
    EXPECT_EQ(project, before);
    EXPECT_EQ(session.getAssets().size(), count);
    const auto dir = fs::temp_directory_path() / "fragmentoy-channel-operation-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    session.save(dir / "project.json");
    const auto texture = std::ranges::find_if(session.getCatalog(), [](const auto& item)
        { return item.kind == Ftoy::Render::StaticMediaKind::Texture2D; });
    ASSERT_NE(texture, session.getCatalog().end());
    fs::copy_file(texture->path, dir / "external.png");
    Ftoy::App::ChannelPatch external;
    external.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, {}, "external.png", -1};
    EXPECT_TRUE(session.updateChannel("image", 0, external));
    EXPECT_EQ(session.getAssets().size(), count + 1);
    EXPECT_FALSE(session.updateChannel("image", 0, external));
    const auto saved = project;
    invalid.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, {}, "missing.png", -1};
    EXPECT_THROW(session.updateChannel("image", 0, invalid), std::runtime_error);
    EXPECT_EQ(project, saved);
    EXPECT_EQ(session.getAssets().size(), count + 1);
    invalid.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Texture2D, {}, "/absolute.png", -1};
    EXPECT_THROW(session.updateChannel("image", 0, invalid), std::runtime_error);
    Ftoy::App::ChannelPatch keyboard;
    keyboard.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Keyboard, {}, {}, -1};
    EXPECT_TRUE(session.updateChannel("image", 0, keyboard));
    EXPECT_EQ(project.image.channels[0].sampler.anisotropy, 4);
    keyboard.repeat = false;
    EXPECT_THROW(session.updateChannel("image", 0, keyboard), std::runtime_error);
    Ftoy::App::ChannelPatch cube;
    cube.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::CubeA, {}, {}, -1};
    EXPECT_TRUE(session.updateChannel("bufferA", 0, cube));
    EXPECT_TRUE(session.updateChannel("cubeA", 0, cube));
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, SourceIdsResolveNamesSourcesAndFiles)
{
    Ftoy::Project::Project project;
    const std::array<const char*, Ftoy::Project::sourceCount> names {
        "image", "bufferA", "bufferB", "bufferC", "bufferD", "common", "cubeA", "sound", "volumeA"
    };
    const std::array<const char*, Ftoy::Project::sourceCount> files {
        "image.glsl", "buffer-a.glsl", "buffer-b.glsl", "buffer-c.glsl", "buffer-d.glsl",
        "common.glsl", "cube-a.glsl", "sound.glsl", "volume-a.glsl"
    };
    for (std::size_t index = 0; index < Ftoy::Project::sourceCount; ++index)
    {
        const auto id = static_cast<Ftoy::Project::SourceId>(index);
        EXPECT_EQ(Ftoy::Project::sourceIdForName(names[index]), id);
        EXPECT_EQ(std::string_view(Ftoy::Project::sourceName(id)), names[index]);
        EXPECT_EQ(project.getSourceFile(id), files[index]);
        if (id != Ftoy::Project::SourceId::Image)
        {
            EXPECT_EQ(project.getSource(id), nullptr);
            Ftoy::App::addPass(project, names[index], "", "", "");
        }
        EXPECT_EQ(Ftoy::App::setShaderSource(project, names[index], names[index]), id);
        const auto* source = std::as_const(project).getSource(id);
        ASSERT_NE(source, nullptr);
        EXPECT_EQ(*source, names[index]);
        EXPECT_EQ(project.getPass(id) == nullptr, id == Ftoy::Project::SourceId::Common);
    }
    EXPECT_FALSE(Ftoy::Project::sourceIdForName("unknown"));
    EXPECT_EQ(project.getSource(Ftoy::Project::SourceId::Count), nullptr);
    EXPECT_EQ(project.image.source, "image");
    EXPECT_EQ(*project.common, "common");
    for (std::size_t i = 0; i < project.buffers.size(); ++i)
        EXPECT_EQ(project.buffers[i]->source, std::string("buffer") + char('A' + i));
    EXPECT_EQ(project.cubeA->source, "cubeA");
    EXPECT_EQ(project.sound->source, "sound");
}

TEST(ProjectOperationsTest, BufferSourceIdAndIndexRoundTrip)
{
    EXPECT_EQ(Ftoy::Project::bufferSourceId(0), Ftoy::Project::SourceId::BufferA);
    EXPECT_EQ(Ftoy::Project::bufferSourceId(1), Ftoy::Project::SourceId::BufferB);
    EXPECT_EQ(Ftoy::Project::bufferSourceId(2), Ftoy::Project::SourceId::BufferC);
    EXPECT_EQ(Ftoy::Project::bufferSourceId(3), Ftoy::Project::SourceId::BufferD);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::bufferSourceId(i)), i);

    EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::SourceId::Image), -1);
    EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::SourceId::Common), -1);
    EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::SourceId::CubeA), -1);
    EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::SourceId::Sound), -1);
    EXPECT_EQ(Ftoy::Project::bufferIndex(Ftoy::Project::SourceId::Count), -1);
}

TEST(ProjectOperationsTest, GeneratedVolumeOperationsClearReferencesAndRetainSampler)
{
    auto project = Ftoy::Project::Project {};
    Ftoy::App::addPass(project, "volumeA", "", "", "", "volume default");
    EXPECT_EQ(project.volumeA->source, "volume default");
    EXPECT_THROW(Ftoy::App::addPass(project, "volumeA", "", ""), std::runtime_error);
    project.buffers[0].emplace();
    project.cubeA.emplace();
    project.sound.emplace();
    project.volumeA->channels[0].source = Ftoy::Project::ChannelSource::Buffer;
    project.volumeA->channels[0].buffer = 0;
    Ftoy::App::removeBuffer(project, 0);
    EXPECT_EQ(project.volumeA->channels[0].source, Ftoy::Project::ChannelSource::None);
    project.buffers[0].emplace();
    for (auto* pass : { &project.image, &*project.buffers[0], &*project.cubeA, &*project.sound })
    {
        pass->channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
        pass->channels[0].sampler.repeat = false;
    }
    Ftoy::App::removePass(project, "volumeA");
    for (const auto* pass : { &project.image, &*project.buffers[0], &*project.cubeA, &*project.sound })
    {
        EXPECT_EQ(pass->channels[0].source, Ftoy::Project::ChannelSource::None);
        EXPECT_FALSE(pass->channels[0].sampler.repeat);
    }
    EXPECT_THROW(Ftoy::App::removePass(project, "volumeA"), std::runtime_error);
    const auto applicable = Ftoy::App::samplerApplicability(Ftoy::Project::ChannelSource::VolumeA);
    EXPECT_TRUE(applicable.filter);
    EXPECT_TRUE(applicable.repeat);
    EXPECT_TRUE(applicable.anisotropy);
    EXPECT_EQ(static_cast<int>(Ftoy::Project::SourceId::VolumeA), 8);
    EXPECT_EQ(static_cast<int>(Ftoy::Project::ChannelSource::VolumeA), 7);
}

TEST(ProjectOperationsTest, GeneratedVolumeDefaultAndGenerationArePreserved)
{
    const auto source = Ftoy::App::loadDefaultVolumeSource(FRAGMENTOY_RESOURCES);
    auto normalizedSource = source;
    std::erase(normalizedSource, '\r');
    EXPECT_EQ(normalizedSource, "void mainVolume(out vec4 fragColor, in vec3 fragCoord)\n{\n"
                      "    fragColor = vec4(0.5, 0.0, 0.0, 0.0);\n}\n");
    auto session = Ftoy::App::ProjectSession(FRAGMENTOY_RESOURCES);
    EXPECT_FALSE(session.getProject().volumeA);
    Ftoy::App::addPass(session.getProject(), "volumeA", "", "", "", source);
    session.getProject().volumeA->channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
    session.getProject().image.channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
    const auto rendered = session.prepareRenderProject();
    ASSERT_TRUE(rendered.volumeA);
    EXPECT_TRUE(rendered.volumeA->channels[0].volumeA);
    EXPECT_TRUE(rendered.image.channels[0].volumeA);
    const auto generation = session.getVolumeGeneration();
    session.removePass("volumeA");
    Ftoy::App::addPass(session.getProject(), "volumeA", "", "", "", source);
    EXPECT_NE(session.getVolumeGeneration(), generation);
}

TEST(ProjectOperationsTest, GeneratedVolumeSaveAsReloadAndCollision)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-volume-save-as";
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto session = Ftoy::App::ProjectSession(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    project.volumeA.emplace();
    project.volumeA->source = "saved volume";
    project.volumeA->channels[0].source = Ftoy::Project::ChannelSource::VolumeA;
    const auto original = dir / "original.json";
    const auto copy = dir / "copy.json";
    session.save(original);
    session.save(copy);
    EXPECT_EQ(session.getProject().getSourceFile(Ftoy::Project::SourceId::VolumeA),
              "copy.json.sources/volume-a.glsl");
    session.getProject().volumeA->source = "unsaved";
    Ftoy::App::reloadProject(session, true);
    ASSERT_TRUE(session.getProject().volumeA);
    EXPECT_EQ(session.getProject().volumeA->source, "saved volume");
    EXPECT_EQ(session.getProject().volumeA->channels[0].source, Ftoy::Project::ChannelSource::VolumeA);
    fs::create_directories(dir / "other.json.sources");
    std::ofstream(dir / "other.json.sources" / "volume-a.glsl") << "protected";
    EXPECT_THROW(session.save(dir / "other.json"), std::runtime_error);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, GeneratedVolumeChannelsUseSharedAtomicOperations)
{
    auto session = Ftoy::App::ProjectSession(FRAGMENTOY_RESOURCES);
    auto& project = session.getProject();
    auto patch = Ftoy::App::ChannelPatch {};
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::VolumeA, {}, {}, -1};
    EXPECT_THROW(session.updateChannel("image", 0, patch), std::runtime_error);
    Ftoy::App::addPass(project, "volumeA", "", "", "", Ftoy::App::loadDefaultVolumeSource(FRAGMENTOY_RESOURCES));
    Ftoy::App::addPass(project, "cubeA", "", "");
    Ftoy::App::addPass(project, "bufferA", "", "");
    Ftoy::App::addPass(project, "sound", "", "", "");
    EXPECT_EQ(Ftoy::App::listPasses(project),
        (std::vector<std::string> {"bufferA", "cubeA", "volumeA", "sound", "image"}));
    patch.repeat = false;
    patch.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    patch.anisotropy = 16;
    for (const auto* name : {"bufferA", "cubeA", "volumeA", "sound", "image"})
        EXPECT_TRUE(session.updateChannel(name, 0, patch));
    const auto before = project;
    patch.anisotropy = 17;
    EXPECT_THROW(session.updateChannel("volumeA", 0, patch), std::runtime_error);
    EXPECT_EQ(project, before);
    patch.anisotropy = 1;
    patch.source->assetId = "illegal";
    EXPECT_THROW(session.updateChannel("volumeA", 0, patch), std::runtime_error);
    EXPECT_EQ(project, before);
    EXPECT_EQ(Ftoy::App::setShaderSource(project, "volumeA", "edited"), Ftoy::Project::SourceId::VolumeA);
    const auto snapshot = mcp::protocol::Json::parse(Ftoy::Project::serializeProjectSnapshot(project));
    EXPECT_EQ(snapshot["passes"]["volumeA"]["source"], "edited");
    EXPECT_EQ(snapshot["passes"]["volumeA"]["sourceFile"], "volume-a.glsl");
    EXPECT_EQ(snapshot["passes"]["volumeA"]["channels"].size(), 4);
    EXPECT_EQ(snapshot["passes"]["volumeA"]["channels"][0]["type"], "volumeA");
    EXPECT_FALSE(snapshot["passes"]["volumeA"]["channels"][0].contains("asset"));
    session.removePass("volumeA");
    for (const auto* name : {"bufferA", "cubeA", "sound", "image"})
    {
        const auto& channel = Ftoy::App::getChannel(project, name, 0);
        EXPECT_EQ(channel.source, Ftoy::Project::ChannelSource::None);
        EXPECT_FALSE(channel.sampler.repeat);
        EXPECT_EQ(channel.sampler.anisotropy, 16);
    }
}

TEST(ProjectOperationsTest, VideoSaveAsRelocatesRelativeAsset)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-video-rebase-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "new");
    const auto source = fs::path(FRAGMENTOY_RESOURCES) / "videos" /
        "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17.webm";
    fs::copy_file(source, dir / "video.webm");
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    auto& channel = session.getProject().image.channels[0];
    channel.source = Ftoy::Project::ChannelSource::Video;
    channel.assetPath = "video.webm";
    Ftoy::App::saveProject(session, dir / "original.json");
    Ftoy::App::openProject(session, dir / "original.json", false);
    Ftoy::App::saveProject(session, dir / "new" / "copy.json");
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../video.webm");
    Ftoy::App::openProject(session, dir / "new" / "copy.json", false);
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "../video.webm");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, VideoRejectsMissingFilesAndStagesExistingFiles)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-invalid-video-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    { std::ofstream file(dir / "invalid.webm"); file << "not a video"; }
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    Ftoy::App::saveProject(session, dir / "project.json");
    Ftoy::App::ChannelPatch patch;
    Ftoy::App::ChannelSourceValue source;
    source.type = Ftoy::Project::ChannelSource::Video;
    source.assetPath = "missing.webm";
    patch.source = source;
    EXPECT_THROW(session.updateChannel("image", 0, patch), std::exception);
    source.assetPath = "invalid.webm";
    patch.source = source;
    EXPECT_TRUE(session.updateChannel("image", 0, patch));
    EXPECT_EQ(session.getProject().image.channels[0].source, Ftoy::Project::ChannelSource::Video);
    EXPECT_EQ(session.getProject().image.channels[0].assetPath, "invalid.webm");
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, VideoChannelCanBeSetQueriedAndRemoved)
{
    const auto dir = fs::temp_directory_path() / "fragmentoy-video-channel-controls";
    fs::remove_all(dir);
    fs::create_directories(dir);
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    Ftoy::App::saveProject(session, dir / "project.json");
    const auto& catalog = session.getCatalog();
    const auto video = std::ranges::find_if(catalog, [](const auto& asset) { return asset.isVideo; });
    ASSERT_NE(video, catalog.end());
    Ftoy::App::ChannelPatch patch;
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Video,
        Ftoy::Project::pathUtf8(video->path.stem()), {}, -1};
    patch.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    patch.repeat = false;
    patch.anisotropy = 8;
    ASSERT_TRUE(session.updateChannel("image", 0, patch));
    const auto& byId = Ftoy::App::getChannel(session.getProject(), "image", 0);
    EXPECT_EQ(byId.source, Ftoy::Project::ChannelSource::Video);
    EXPECT_EQ(byId.assetId, patch.source->assetId);
    EXPECT_FALSE(byId.sampler.repeat);
    EXPECT_EQ(byId.sampler.filter, Ftoy::Project::ProjectSampler::Filter::Mipmap);
    EXPECT_EQ(byId.sampler.anisotropy, 8);
    const auto snapshot = mcp::protocol::Json::parse(Ftoy::Project::serializeProjectSnapshot(session.getProject()));
    EXPECT_EQ(snapshot["passes"]["image"]["channels"][0]["type"], "video");
    EXPECT_EQ(snapshot["passes"]["image"]["channels"][0]["asset"]["id"], byId.assetId);
    fs::copy_file(video->path, dir / "external.webm");
    patch.source = Ftoy::App::ChannelSourceValue {Ftoy::Project::ChannelSource::Video, {}, "external.webm", -1};
    ASSERT_TRUE(session.updateChannel("image", 0, patch));
    EXPECT_EQ(Ftoy::App::getChannel(session.getProject(), "image", 0).assetPath, "external.webm");
    patch = {};
    patch.source = Ftoy::App::ChannelSourceValue {};
    ASSERT_TRUE(session.updateChannel("image", 0, patch));
    const auto& removed = Ftoy::App::getChannel(session.getProject(), "image", 0);
    EXPECT_EQ(removed.source, Ftoy::Project::ChannelSource::None);
    EXPECT_EQ(removed.sampler.anisotropy, 8);
    fs::remove_all(dir);
}

TEST(ProjectOperationsTest, CopyVideoBindingPreservesIdentitySamplerAndOrientation)
{
    Ftoy::Project::Project project;
    auto source = Ftoy::Project::ProjectChannel {};
    source.source = Ftoy::Project::ChannelSource::Video;
    source.assetId = "video-stem";
    source.sampler.repeat = false;
    source.sampler.filter = Ftoy::Project::ProjectSampler::Filter::Mipmap;
    source.sampler.anisotropy = 8;
    source.flipY = false;
    const auto byId = Ftoy::App::makeChannelCandidate(project, {}, Ftoy::App::copyVideoBinding(source));
    EXPECT_EQ(byId, source);
    source.assetId.clear();
    source.assetPath = "media/video.webm";
    source.flipY = true;
    const auto byPath = Ftoy::App::makeChannelCandidate(project, byId, Ftoy::App::copyVideoBinding(source));
    EXPECT_EQ(byPath, source);
    source.source = Ftoy::Project::ChannelSource::Texture2D;
    EXPECT_THROW(Ftoy::App::copyVideoBinding(source), std::runtime_error);
}
