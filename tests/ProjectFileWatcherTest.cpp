#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include <gtest/gtest.h>

#include "App/ProjectFileWatcher.hpp"


TEST(ProjectFileWatcherTest, PublishesOnlyStableDistinctSnapshots)
{
    using Ftoy::App::FileRevisionTracker;
    using Ftoy::Project::FileRevision;
    const auto initial = std::vector<FileRevision> { { "a", "original" }, { "b", "before" } };
    const auto first = std::vector<FileRevision> { { "a", "modified" }, { "b", "before" } };
    const auto burst = std::vector<FileRevision> { { "a", "modified" }, { "b", "after" } };
    auto tracker = FileRevisionTracker(initial);
    EXPECT_FALSE(tracker.observe(initial));
    EXPECT_FALSE(tracker.observe(first));
    EXPECT_FALSE(tracker.observe(burst));
    EXPECT_EQ(tracker.observe(burst), burst);
    EXPECT_FALSE(tracker.observe(burst));
    EXPECT_FALSE(tracker.observe(initial));
    EXPECT_EQ(tracker.observe(initial), initial);
}

TEST(ProjectFileWatcherTest, ReadsContentsReplacementDeletionAndRecreation)
{
    const auto directory = std::filesystem::temp_directory_path() / "fragmentoy-watch-revision-test";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const auto path = directory / "shader.glsl";
    std::ofstream(path, std::ios::binary) << "abc";
    const auto originalTime = std::filesystem::last_write_time(path);
    const auto original = Ftoy::App::readFileRevision(path);
    ASSERT_TRUE(original);
    ASSERT_EQ(original->contents, "abc");
    const auto replacement = directory / "replacement";
    std::ofstream(replacement, std::ios::binary) << "xyz";
    std::filesystem::last_write_time(replacement, originalTime);
#ifdef _WIN32
    ASSERT_NE(MoveFileExW(replacement.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING), 0);
#else
    std::filesystem::rename(replacement, path);
#endif
    const auto changed = Ftoy::App::readFileRevision(path);
    ASSERT_TRUE(changed);
    EXPECT_EQ(changed->contents, "xyz");
    EXPECT_NE(original, changed);
    std::filesystem::remove(path);
    const auto missing = Ftoy::App::readFileRevision(path);
    ASSERT_TRUE(missing);
    EXPECT_FALSE(missing->contents);
    std::ofstream(path, std::ios::binary) << "abc";
    EXPECT_EQ(Ftoy::App::readFileRevision(path), original);
    std::filesystem::remove_all(directory);
}

TEST(ProjectFileWatcherTest, StopsWithAndWithoutActiveFiles)
{
    auto watcher = Ftoy::App::ProjectFileWatcher {};
    EXPECT_NE(watcher.setFiles({ { "file", "content" } }), 0);
    EXPECT_NE(watcher.setFiles({}), 0);
    EXPECT_FALSE(watcher.takeChanges());
}
