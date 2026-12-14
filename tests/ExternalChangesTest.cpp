#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "App/ExternalChanges.hpp"
#include "Project/ProjectPaths.hpp"


using Ftoy::App::ExternalChanges;
using Ftoy::App::ExternalChangesAction;
using Ftoy::App::ExternalChangesDecision;
using Ftoy::App::ProjectSession;
using Ftoy::Project::FileRevision;
using Ftoy::Project::SourceId;

class ExternalChangesTest : public ::testing::Test
{
protected:
    ExternalChangesTest()
        : directory(std::filesystem::temp_directory_path() /
              ("fragmentoy-external-changes-" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))),
          session(FRAGMENTOY_RESOURCES)
    {
        std::filesystem::create_directories(directory);
        session.getProject().common = "original common";
        session.save(directory / "project.json");
    }

    ~ExternalChangesTest() override
    {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }

    std::vector<FileRevision> changed(const SourceId id, const std::string& contents) const
    {
        auto files = session.getFileRevisions();
        const auto path = (session.getPath().parent_path() /
            Ftoy::Project::utf8Path(session.getSavedProject().getSourceFile(id))).lexically_normal();
        for (auto& file : files)
            if (file.path == path)
                file.contents = contents;
        return files;
    }

    std::filesystem::path directory;
    ProjectSession session;
};

TEST_F(ExternalChangesTest, PolicyDependsOnAutomaticModeAndAffectedSourceConflict)
{
    auto changes = ExternalChanges(session);
    changes.submit(changed(SourceId::Image, "external"));
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Apply);
    session.getProject().image.source = "local";
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::Yes, false), ExternalChangesAction::Confirm);
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::Yes, true), ExternalChangesAction::Apply);
    session.getProject().image.source = "external";
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Apply);
}

TEST_F(ExternalChangesTest, AlwaysLoadDoesNotAuthorizeDiscardingLaterChanges)
{
    auto changes = ExternalChanges(session);
    changes.submit(changed(SourceId::Image, "first"));
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::AlwaysLoad, false), ExternalChangesAction::Apply);
    session.acceptSourceRevision(SourceId::Image, "first");
    changes.acknowledge();
    auto second = changed(SourceId::Image, "second");
    changes.submit(std::move(second));
    session.getProject().image.source = "local";
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
}

TEST_F(ExternalChangesTest, RejectAcknowledgesOnlyThatRevisionAndLeavesDirtyState)
{
    auto changes = ExternalChanges(session);
    session.getProject().image.source = "local";
    const auto first = changed(SourceId::Image, "first");
    changes.submit(first);
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::No, true), ExternalChangesAction::Acknowledge);
    changes.acknowledge();
    changes.submit(first);
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::None, false), ExternalChangesAction::None);
    EXPECT_TRUE(session.isDirty());
    changes.submit(changed(SourceId::Image, "second"));
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
}

TEST_F(ExternalChangesTest, FailedBatchIsSuppressedUntilAnotherRevisionAndRemainsUnacknowledged)
{
    auto changes = ExternalChanges(session);
    auto first = changed(SourceId::Image, "external image");
    const auto commonPath = (session.getPath().parent_path() /
        Ftoy::Project::utf8Path(session.getSavedProject().getSourceFile(SourceId::Common))).lexically_normal();
    for (auto& file : first)
        if (file.path == commonPath)
            file.contents.reset();
    changes.submit(first);
    changes.fail();
    changes.submit(first);
    EXPECT_FALSE(changes.hasPending());
    auto second = first;
    for (auto& file : second)
        if (file.path == commonPath)
            file.contents = "restored common";
    changes.submit(second);
    EXPECT_EQ(changes.getChanges().size(), 2u);
}

TEST_F(ExternalChangesTest, SaveAndProjectSwitchInvalidatePendingDecisions)
{
    auto changes = ExternalChanges(session);
    changes.submit(changed(SourceId::Image, "external"));
    session.save(session.getPath());
    EXPECT_TRUE(changes.synchronize());
    EXPECT_FALSE(changes.hasPending());
    changes.submit(session.getFileRevisions());
    EXPECT_EQ(changes.getAction(false, ExternalChangesDecision::None, false), ExternalChangesAction::None);
    changes.submit(changed(SourceId::Image, "other"));
    session.create();
    EXPECT_TRUE(changes.synchronize());
    EXPECT_FALSE(changes.hasPending());
    EXPECT_TRUE(changes.getAcknowledged().empty());
}

TEST_F(ExternalChangesTest, MalformedManifestFailurePreservesSessionAndCanRecover)
{
    auto changes = ExternalChanges(session);
    const auto original = session.getFileRevisions();
    session.getProject().metadata.title = "unsaved title";
    const auto working = session.getProject();
    const auto saved = session.getSavedProject();
    auto malformed = original;
    malformed.front().contents = "{ malformed";
    {
        auto file = std::ofstream(session.getPath(), std::ios::binary | std::ios::trunc);
        file << *malformed.front().contents;
    }
    changes.submit(malformed);
    EXPECT_TRUE(changes.hasConflict(changes.getChanges()));
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
    EXPECT_THROW(Ftoy::App::reloadProject(session, true), std::exception);
    changes.fail();
    EXPECT_EQ(session.getProject(), working);
    EXPECT_EQ(session.getSavedProject(), saved);
    EXPECT_EQ(session.getFileRevisions(), original);
    EXPECT_TRUE(session.isDirty());
    changes.submit(malformed);
    EXPECT_FALSE(changes.hasPending());

    auto repaired = malformed;
    repaired.front().contents = *original.front().contents + " ";
    {
        auto file = std::ofstream(session.getPath(), std::ios::binary | std::ios::trunc);
        file << *repaired.front().contents;
    }
    changes.submit(repaired);
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::Yes, true), ExternalChangesAction::Apply);
    EXPECT_NO_THROW(Ftoy::App::reloadProject(session, true));
    EXPECT_EQ(session.getProject(), saved);
    EXPECT_FALSE(session.isDirty());
}

TEST_F(ExternalChangesTest, TracksEverySavedPassUsingNestedUtf8PathsAfterLocalChanges)
{
    auto& project = session.getProject();
    for (auto& buffer : project.buffers)
        buffer.emplace();
    project.common = "common";
    project.cubeA.emplace();
    project.volumeA.emplace();
    project.sound.emplace();
    for (std::size_t i = 0; i < Ftoy::Project::sourceCount; ++i)
    {
        const auto id = static_cast<SourceId>(i);
        project.getSourceFile(id) = "папка/вложено/source-" + std::to_string(i) + ".glsl";
    }
    session.save(session.getPath());
    auto changes = ExternalChanges(session);
    auto revisions = session.getFileRevisions();
    ASSERT_EQ(revisions.size(), Ftoy::Project::sourceCount + 1);
    project.buffers[0].reset();
    project.getSourceFile(SourceId::Image) = "local-remap.glsl";
    for (std::size_t i = 0; i < Ftoy::Project::sourceCount; ++i)
    {
        const auto id = static_cast<SourceId>(i);
        const auto path = (session.getPath().parent_path() /
            Ftoy::Project::utf8Path(session.getSavedProject().getSourceFile(id))).lexically_normal();
        EXPECT_EQ(changes.sourceIdForPath(path), id);
        for (auto& revision : revisions)
            if (revision.path == path)
                revision.contents = "external " + std::to_string(i);
    }
    changes.submit(revisions);
    EXPECT_EQ(changes.getChanges().size(), Ftoy::Project::sourceCount);
    EXPECT_TRUE(changes.hasConflict(changes.getChanges()));
    EXPECT_EQ(changes.getAction(true, ExternalChangesDecision::None, false), ExternalChangesAction::Confirm);
}
