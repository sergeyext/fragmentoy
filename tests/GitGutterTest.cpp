#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <git2.h>
#include <gtest/gtest.h>

#include "App/GitGutter.hpp"


TEST(GitGutterTest, KeepsUnambiguousMarkersWhileEditsArePending)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-retain-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    Ftoy::Project::Project project;
    project.image.source = "a\nb\nc\nd\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    {
        Ftoy::App::GitGutter gutter;
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        using enum Ftoy::Git::LineChangeKind;
        const auto original = std::vector<Ftoy::Git::LineChange> { { Added, 0, 4 } };
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
        project.image.source = "a\nb1\nc\nd\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 1ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
        gutter.update(projectPath, project, initial + 100ms, true);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
        project.image.source = "a\nb1\nnew\nc\nd\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 101ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> {
            { Added, 0, 2 }, { Added, 3, 2 } }));
        gutter.update(projectPath, project, initial + 251ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 251ms, true);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> { { Added, 0, 5 } }));
        project.image.source = "start\nsame\nsame\nend\n";
        gutter.update(projectPath, project, initial + 252ms, true);
        gutter.update(projectPath, project, initial + 402ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 402ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> { { Added, 0, 4 } }));
        project.image.source = "start\nsame\nsame\nsame\nend\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 403ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> {
            { Added, 0, 1 }, { Added, 4, 1 } }));
        project.getSourceFile(Ftoy::Project::SourceId::Image) = "different.glsl";
        gutter.update(projectPath, project, initial + 404ms, true);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, RemapsDeletionBoundariesAcrossEdits)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-boundary-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    std::ofstream(path / "image.glsl") << "a\nb\nc\nd\n";
    git_index* index = nullptr;
    ASSERT_EQ(git_repository_index(&index, repository), 0);
    ASSERT_EQ(git_index_add_bypath(index, "image.glsl"), 0);
    git_oid treeId {};
    ASSERT_EQ(git_index_write_tree(&treeId, index), 0);
    git_index_free(index);
    git_tree* tree = nullptr;
    ASSERT_EQ(git_tree_lookup(&tree, repository, &treeId), 0);
    git_signature* signature = nullptr;
    ASSERT_EQ(git_signature_now(&signature, "Test", "test@example.invalid"), 0);
    git_oid commitId {};
    ASSERT_EQ(git_commit_create(&commitId, repository, "HEAD", signature, signature, nullptr,
        "initial", tree, 0, nullptr), 0);
    git_tree_free(tree);
    git_signature_free(signature);
    Ftoy::Project::Project project;
    project.image.source = "a\nc\nd\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    {
        Ftoy::App::GitGutter gutter;
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        using enum Ftoy::Git::LineChangeKind;
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> { { Deleted, 1, 1 } }));
        project.image.source = "a!\nc\nd\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 1ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> { { Deleted, 1, 1 } }));
        project.image.source = "new\na!\nc\nd\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 2ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], (std::vector<Ftoy::Git::LineChange> { { Deleted, 2, 1 } }));
        project.image.source = "new\na!\nd\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 3ms);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, DebouncesEditsAndMapsPasses)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-coordinator-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    Ftoy::Project::Project project;
    project.image.source = "image\n";
    project.common = "common\n";
    project.buffers[3] = Ftoy::Project::ProjectPass {};
    project.buffers[3]->source = "buffer\n";
    project.cubeA.emplace();
    project.cubeA->source = "cube\nfirst\nsecond\n";
    project.sound.emplace().source = "sound\n";
    project.getSourceFile(Ftoy::Project::SourceId::Common) = "custom/common.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::BufferD) = "custom/buffer-d.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::CubeA) = "custom/cube-a.glsl";
    project.getSourceFile(Ftoy::Project::SourceId::Sound) = "custom/sound.glsl";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    {
        Ftoy::App::GitGutter gutter;
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::BufferD)].size(), 1);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Common)].size(), 1);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::CubeA)].size(), 1);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Sound)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::CubeA)][0].count, 3);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::BufferA)].empty());
        project.image.source = "one\ntwo\n";
        gutter.update(projectPath, project, initial + 10ms, true);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
        gutter.update(projectPath, project, initial + 100ms, true);
        gutter.waitForIdle();
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
        gutter.update(projectPath, project, initial + 161ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 161ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].count, 2);
        gutter.reset();
        for (const auto& markers : gutter.getMarkers())
            EXPECT_TRUE(markers.empty());
        gutter.update(projectPath, project, initial + 162ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 162ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        gutter.update({}, project, initial + 163ms, true);
        for (const auto& markers : gutter.getMarkers())
            EXPECT_TRUE(markers.empty());
        gutter.reset();
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, RefreshesHeadAndEligibilityOnFocusAndPoll)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-refresh-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    Ftoy::Project::Project project;
    project.image.source = "committed\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 2s;
    {
        Ftoy::App::GitGutter gutter;
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        std::ofstream(path / "image.glsl", std::ios::binary) << "committed\n";
        git_index* index = nullptr;
        ASSERT_EQ(git_repository_index(&index, repository), 0);
        ASSERT_EQ(git_index_add_bypath(index, "image.glsl"), 0);
        ASSERT_EQ(git_index_write(index), 0);
        git_oid treeId {};
        ASSERT_EQ(git_index_write_tree(&treeId, index), 0);
        git_index_free(index);
        git_tree* tree = nullptr;
        ASSERT_EQ(git_tree_lookup(&tree, repository, &treeId), 0);
        git_signature* signature = nullptr;
        ASSERT_EQ(git_signature_now(&signature, "Test", "test@example.com"), 0);
        git_oid commitId {};
        ASSERT_EQ(git_commit_create(&commitId, repository, "HEAD", signature, signature, nullptr,
            "initial", tree, 0, nullptr), 0);
        git_signature_free(signature);
        git_tree_free(tree);
        gutter.update(projectPath, project, initial + 100ms, false);
        gutter.update(projectPath, project, initial + 101ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 101ms, true);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
        std::ofstream(path / "image.glsl", std::ios::binary) << "next commit\n";
        ASSERT_EQ(git_repository_index(&index, repository), 0);
        ASSERT_EQ(git_index_add_bypath(index, "image.glsl"), 0);
        ASSERT_EQ(git_index_write(index), 0);
        ASSERT_EQ(git_index_write_tree(&treeId, index), 0);
        git_index_free(index);
        ASSERT_EQ(git_tree_lookup(&tree, repository, &treeId), 0);
        ASSERT_EQ(git_signature_now(&signature, "Test", "test@example.com"), 0);
        git_commit* parent = nullptr;
        ASSERT_EQ(git_commit_lookup(&parent, repository, &commitId), 0);
        const git_commit* parents[] { parent };
        git_oid nextCommit {};
        ASSERT_EQ(git_commit_create(&nextCommit, repository, "HEAD", signature, signature, nullptr,
            "second", tree, 1, parents), 0);
        git_commit_free(parent);
        git_signature_free(signature);
        git_tree_free(tree);
        gutter.update(projectPath, project, initial + 1102ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 1102ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].kind, Ftoy::Git::LineChangeKind::Modified);
        project.getSourceFile(Ftoy::Project::SourceId::Image) = "new.glsl";
        std::ofstream(path / ".gitignore") << "new.glsl\n";
        gutter.update(projectPath, project, initial + 1103ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 1103ms, true);
        EXPECT_TRUE(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].empty());
        std::filesystem::remove(path / ".gitignore");
        gutter.update(projectPath, project, initial + 2200ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 2200ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].kind, Ftoy::Git::LineChangeKind::Added);
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, DiscardsQueuedResultsOnProjectResetAndStops)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-reset-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    Ftoy::Project::Project project;
    project.image.source = "old\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    {
        Ftoy::App::GitGutter gutter;
        gutter.update(projectPath, project, initial, true);
        gutter.reset();
        project.image.source = "new\nnew\n";
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].count, 2);
        project.image.source = "pending\n";
        gutter.update(projectPath, project, initial + 1ms, true);
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, RetainsMarkersWhenAnOlderEditIsInFlight)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-retain-inflight-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    std::mutex mutex;
    std::condition_variable changed;
    auto calls = 0;
    auto entered = false;
    auto release = false;
    Ftoy::Project::Project project;
    project.image.source = "a\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    {
        Ftoy::App::GitGutter gutter([&]
        {
            std::unique_lock lock(mutex);
            if (++calls == 2)
            {
                entered = true;
                changed.notify_all();
                changed.wait(lock, [&] { return release; });
            }
        });
        gutter.update(projectPath, project, initial, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        const auto original = gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)];
        ASSERT_EQ(original.size(), 1u);
        project.image.source = "ab\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 1ms);
        gutter.update(projectPath, project, initial + 151ms, true);
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return entered; });
        }
        project.image.source = "abc\n";
        gutter.sourceEdited(Ftoy::Project::SourceId::Image, project.image.source, initial + 152ms);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
        {
            std::lock_guard lock(mutex);
            release = true;
        }
        changed.notify_all();
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 153ms, true);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
        gutter.update(projectPath, project, initial + 302ms, true);
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 302ms, true);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)], original);
    }
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}

TEST(GitGutterTest, RejectsInFlightOldGenerationAndJoinsActiveWorker)
{
    using namespace std::chrono_literals;
    git_libgit2_init();
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-gutter-inflight-test";
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    git_repository* repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    Ftoy::Project::Project project;
    project.image.source = "old\n";
    const auto projectPath = path / "test.fragmentoy.json";
    const auto initial = Ftoy::App::GitGutter::Clock::time_point {} + 1s;
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false;
    bool release = false;
    auto beforeWork = [&]
    {
        std::unique_lock lock(mutex);
        if (!entered)
        {
            entered = true;
            changed.notify_all();
            changed.wait(lock, [&] { return release; });
        }
    };
    {
        Ftoy::App::GitGutter gutter(beforeWork);
        gutter.update(projectPath, project, initial, true);
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return entered; });
        }
        gutter.reset();
        project.image.source = "new\nnew\n";
        gutter.update(projectPath, project, initial, true);
        {
            std::lock_guard lock(mutex);
            release = true;
        }
        changed.notify_all();
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].count, 2);
    }
    entered = false;
    release = false;
    {
        project.image.source = "old\n";
        Ftoy::App::GitGutter gutter(beforeWork);
        gutter.update(projectPath, project, initial, true);
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return entered; });
        }
        project.image.source = "revised\nrevised\n";
        gutter.update(projectPath, project, initial + 1ms, true);
        gutter.update(projectPath, project, initial + 151ms, true);
        {
            std::lock_guard lock(mutex);
            release = true;
        }
        changed.notify_all();
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 151ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].count, 2);
    }
    entered = false;
    release = false;
    {
        project.image.source = "old\n";
        project.getSourceFile(Ftoy::Project::SourceId::Image) = "first.glsl";
        Ftoy::App::GitGutter gutter(beforeWork);
        gutter.update(projectPath, project, initial, true);
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return entered; });
        }
        project.image.source = "new\nnew\nnew\n";
        project.getSourceFile(Ftoy::Project::SourceId::Image) = "second.glsl";
        gutter.update(projectPath, project, initial + 1ms, true);
        {
            std::lock_guard lock(mutex);
            release = true;
        }
        changed.notify_all();
        gutter.waitForIdle();
        gutter.update(projectPath, project, initial + 1ms, true);
        ASSERT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)].size(), 1);
        EXPECT_EQ(gutter.getMarkers()[Ftoy::Project::sourceIndex(Ftoy::Project::SourceId::Image)][0].count, 3);
    }
    entered = false;
    release = false;
    auto gutter = std::make_unique<Ftoy::App::GitGutter>(beforeWork);
    gutter->update(projectPath, project, initial, true);
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return entered; });
    }
    std::promise<void> started;
    std::promise<void> finished;
    auto startedFuture = started.get_future();
    auto finishedFuture = finished.get_future();
    std::thread destroyer([owned = std::move(gutter), &started, &finished]() mutable
    {
        started.set_value();
        owned.reset();
        finished.set_value();
    });
    startedFuture.wait();
    EXPECT_EQ(finishedFuture.wait_for(0ms), std::future_status::timeout);
    {
        std::lock_guard lock(mutex);
        release = true;
    }
    changed.notify_all();
    destroyer.join();
    EXPECT_EQ(finishedFuture.wait_for(0ms), std::future_status::ready);
    git_repository_free(repository);
    git_libgit2_shutdown();
    std::filesystem::remove_all(path);
}
