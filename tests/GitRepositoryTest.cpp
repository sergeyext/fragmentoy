#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <git2.h>
#include <gtest/gtest.h>

#include "Git/GitRepository.hpp"


class GitRepositoryTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        git_libgit2_init();
        path = std::filesystem::temp_directory_path() / ("fragmentoy-git-test-" +
            std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    }

    void TearDown() override
    {
        git_repository_free(repository);
        std::filesystem::remove_all(path);
        git_libgit2_shutdown();
    }

    void write(const std::string& name, const std::string& value)
    {
        const auto file = path / std::filesystem::path(reinterpret_cast<const char8_t*>(name.c_str()));
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << value;
    }

    void stage(const char* name)
    {
        git_index* index = nullptr;
        ASSERT_EQ(git_repository_index(&index, repository), 0);
        ASSERT_EQ(git_index_add_bypath(index, name), 0);
        ASSERT_EQ(git_index_write(index), 0);
        git_index_free(index);
    }

    void commit()
    {
        git_index* index = nullptr;
        ASSERT_EQ(git_repository_index(&index, repository), 0);
        git_oid treeId {};
        ASSERT_EQ(git_index_write_tree(&treeId, index), 0);
        git_index_free(index);
        git_tree* tree = nullptr;
        ASSERT_EQ(git_tree_lookup(&tree, repository, &treeId), 0);
        git_signature* signature = nullptr;
        ASSERT_EQ(git_signature_now(&signature, "Test", "test@example.com"), 0);
        git_oid commitId {};
        git_commit* parent = nullptr;
        git_object* head = nullptr;
        if (git_revparse_single(&head, repository, "HEAD^{commit}") == 0)
            parent = reinterpret_cast<git_commit*>(head);
        const git_commit* parents[] { parent };
        ASSERT_EQ(git_commit_create(&commitId, repository, "HEAD", signature, signature, nullptr, "test", tree,
            parent == nullptr ? 0 : 1, parent == nullptr ? nullptr : parents), 0);
        git_object_free(head);
        git_signature_free(signature);
        git_tree_free(tree);
    }

    std::filesystem::path path;
    git_repository* repository = nullptr;
};

TEST_F(GitRepositoryTest, ReadsHeadInsteadOfWorkingTreeOrIndex)
{
    write("nested/image.glsl", "head\n");
    stage("nested/image.glsl");
    commit();
    write("nested/image.glsl", "staged\n");
    stage("nested/image.glsl");
    write("nested/image.glsl", "working\n");
    Ftoy::Git::GitRepository reader;
    const auto baseline = reader.readBaseline(path / "nested/image.glsl");
    EXPECT_EQ(baseline.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_EQ(baseline.text, "head\n");
    EXPECT_FALSE(baseline.head.empty());
    commit();
    EXPECT_NE(reader.readBaseline(path / "nested/image.glsl").head, baseline.head);
}

TEST_F(GitRepositoryTest, CachedBaselineIsBoundToRepositoryPathAndHead)
{
    write("first.glsl", "first\n");
    write("second.glsl", "second\n");
    stage("first.glsl");
    stage("second.glsl");
    commit();
    Ftoy::Git::GitRepository reader;
    const auto first = reader.readBaseline(path / "first.glsl");
    EXPECT_EQ(reader.readBaseline(path / "first.glsl", &first).text, "first\n");
    EXPECT_EQ(reader.readBaseline(path / "second.glsl", &first).text, "second\n");
    write("first.glsl", "new head\n");
    stage("first.glsl");
    commit();
    EXPECT_EQ(reader.readBaseline(path / "first.glsl", &first).text, "new head\n");
}

TEST_F(GitRepositoryTest, HandlesUnbornIgnoredStagedAndEmptyFiles)
{
    write(".gitignore", "ignored.glsl\n");
    write("ignored.glsl", "ignored");
    Ftoy::Git::GitRepository reader;
    EXPECT_EQ(reader.readBaseline(path / "new.glsl").status, Ftoy::Git::BaselineStatus::NewFile);
    EXPECT_EQ(reader.readBaseline(path / "ignored.glsl").status, Ftoy::Git::BaselineStatus::Unavailable);
    write("empty.glsl", "");
    stage("empty.glsl");
    commit();
    const auto empty = reader.readBaseline(path / "empty.glsl");
    EXPECT_EQ(empty.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_TRUE(empty.text.empty());
    EXPECT_EQ(reader.readBaseline(path.parent_path() / "outside-no-repository.glsl").status,
        Ftoy::Git::BaselineStatus::Unavailable);
}

TEST_F(GitRepositoryTest, StagedIgnoredPathAndRemovedIndexEntry)
{
    write(".gitignore", "ignored.glsl\n");
    write("ignored.glsl", "staged");
    stage("ignored.glsl");
    Ftoy::Git::GitRepository reader;
    EXPECT_EQ(reader.readBaseline(path / "ignored.glsl").status, Ftoy::Git::BaselineStatus::NewFile);
    commit();
    git_index* index = nullptr;
    ASSERT_EQ(git_repository_index(&index, repository), 0);
    ASSERT_EQ(git_index_remove_bypath(index, "ignored.glsl"), 0);
    ASSERT_EQ(git_index_write(index), 0);
    git_index_free(index);
    const auto baseline = reader.readBaseline(path / "ignored.glsl");
    EXPECT_EQ(baseline.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_EQ(baseline.text, "staged");
}

TEST_F(GitRepositoryTest, DetachedHeadUnicodeAndBinary)
{
    const auto unicodeName = std::string("nested/\xD1\x82\xD0\xB5\xD1\x81\xD1\x82.glsl");
    write(unicodeName, "unicode\n");
    write("binary.glsl", std::string("a\0b", 3));
    stage(unicodeName.c_str());
    stage("binary.glsl");
    commit();
    git_object* head = nullptr;
    ASSERT_EQ(git_revparse_single(&head, repository, "HEAD^{commit}"), 0);
    ASSERT_EQ(git_repository_set_head_detached(repository, git_object_id(head)), 0);
    git_object_free(head);
    Ftoy::Git::GitRepository reader;
    const auto value = reader.readBaseline(path / std::filesystem::path(reinterpret_cast<const char8_t*>(unicodeName.c_str())));
    EXPECT_EQ(value.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_EQ(value.text, "unicode\n");
    EXPECT_EQ(reader.readBaseline(path / "binary.glsl").status, Ftoy::Git::BaselineStatus::Unavailable);
    EXPECT_EQ(reader.readBaseline(path / "nested").status, Ftoy::Git::BaselineStatus::Unavailable);
}

TEST_F(GitRepositoryTest, RejectsSymlinkEscapingWorktree)
{
    const auto outside = path.parent_path() / (path.filename().string() + "-outside");
    std::filesystem::create_directories(outside);
    std::error_code error;
    std::filesystem::create_directory_symlink(outside, path / "escape", error);
    if (error)
    {
        std::filesystem::remove_all(outside);
        GTEST_SKIP() << "Directory symlinks unavailable: " << error.message();
    }
    Ftoy::Git::GitRepository reader;
    EXPECT_EQ(reader.readBaseline(path / "escape" / "image.glsl").status, Ftoy::Git::BaselineStatus::Unavailable);
    std::filesystem::remove_all(outside);
}

TEST_F(GitRepositoryTest, LinkedWorktreeAndRepositoryStateRemainUnchanged)
{
    write("image.glsl", "committed\n");
    stage("image.glsl");
    commit();
    const auto linked = path.parent_path() / (path.filename().string() + "-linked");
    git_worktree* worktree = nullptr;
    const auto linkedString = linked.string();
    const auto code = git_worktree_add(&worktree, repository, "linked", linkedString.c_str(), nullptr);
    if (code != 0)
        GTEST_SKIP() << "libgit2 could not create a linked worktree";
    git_worktree_free(worktree);
    git_repository* linkedRepository = nullptr;
    ASSERT_EQ(git_repository_open(&linkedRepository, linkedString.c_str()), 0);
    git_object* before = nullptr;
    ASSERT_EQ(git_revparse_single(&before, linkedRepository, "HEAD^{commit}"), 0);
    const auto headId = *git_object_id(before);
    git_object_free(before);
    const auto indexPath = std::filesystem::path(git_repository_path(linkedRepository)) / "index";
    std::ifstream beforeIndex(indexPath, std::ios::binary);
    const std::string indexBefore((std::istreambuf_iterator<char>(beforeIndex)), {});
    Ftoy::Git::GitRepository reader;
    const auto baseline = reader.readBaseline(linked / "image.glsl");
    EXPECT_EQ(baseline.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_EQ(baseline.text, "committed\n");
    git_object* after = nullptr;
    ASSERT_EQ(git_revparse_single(&after, linkedRepository, "HEAD^{commit}"), 0);
    EXPECT_TRUE(git_oid_equal(&headId, git_object_id(after)));
    git_object_free(after);
    std::ifstream afterIndex(indexPath, std::ios::binary);
    const std::string indexAfter((std::istreambuf_iterator<char>(afterIndex)), {});
    EXPECT_EQ(indexBefore, indexAfter);
    git_repository_free(linkedRepository);
    std::filesystem::remove_all(linked);
}

TEST_F(GitRepositoryTest, RejectsPathsBelowCommittedFiles)
{
    write("file", "data");
    stage("file");
    commit();
    Ftoy::Git::GitRepository reader;
    EXPECT_NE(reader.readBaseline(path / "file" / "child.glsl").status, Ftoy::Git::BaselineStatus::NewFile);
}

TEST_F(GitRepositoryTest, MissingHeadObjectIsAnErrorRatherThanUnborn)
{
    std::ofstream(path / ".git/HEAD") << "ref: refs/heads/missing-object\n";
    std::ofstream(path / ".git/refs/heads/missing-object")
        << "1111111111111111111111111111111111111111\n";
    Ftoy::Git::GitRepository reader;
    EXPECT_EQ(reader.readBaseline(path / "image.glsl").status, Ftoy::Git::BaselineStatus::Error);
}

TEST_F(GitRepositoryTest, FindsNestedRepositoryThroughInternalDirectorySymlink)
{
    const auto outer = path;
    auto* outerRepository = repository;
    path /= "nested";
    std::filesystem::create_directories(path);
    repository = nullptr;
    ASSERT_EQ(git_repository_init(&repository, path.string().c_str(), 0), 0);
    write("image.glsl", "nested baseline\n");
    stage("image.glsl");
    commit();
    git_repository_free(repository);
    repository = outerRepository;
    path = outer;

    std::error_code error;
    std::filesystem::create_directory_symlink("nested", path / "alias", error);
    if (error)
        GTEST_SKIP() << "Directory symlinks unavailable: " << error.message();
    Ftoy::Git::GitRepository reader;
    const auto baseline = reader.readBaseline(path / "alias" / "image.glsl");
    EXPECT_EQ(baseline.status, Ftoy::Git::BaselineStatus::Committed);
    EXPECT_EQ(baseline.text, "nested baseline\n");
}
