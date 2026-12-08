#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include <git2.h>

#include "GitRepository.hpp"


namespace Ftoy::Git
{

template<typename T, void (*Release)(T*)>
using GitPtr = std::unique_ptr<T, decltype(Release)>;

static std::string toUtf8(const std::filesystem::path& path)
{
    const auto value = path.generic_u8string();
    return { reinterpret_cast<const char*>(value.data()), value.size() };
}

static Baseline failure()
{
    const auto* error = git_error_last();
    Baseline result;
    result.status = BaselineStatus::Error;
    if (error != nullptr && error->message != nullptr)
        result.error = error->message;
    return result;
}

static Baseline filesystemFailure(const std::error_code& error)
{
    Baseline result;
    result.status = BaselineStatus::Error;
    result.error = error.message();
    return result;
}

GitRepository::GitRepository()
    : initialized(git_libgit2_init() >= 0)
{
}

GitRepository::~GitRepository()
{
    if (initialized)
        git_libgit2_shutdown();
}

Baseline GitRepository::readBaseline(const std::filesystem::path& shaderPath, const Baseline* cached) const
{
    if (!initialized)
        return failure();
    if (!shaderPath.is_absolute())
        return {};
    std::error_code ec;
    if (std::filesystem::is_directory(shaderPath, ec) || std::filesystem::is_symlink(shaderPath, ec))
        return {};
    ec.clear();
    const auto target = std::filesystem::weakly_canonical(shaderPath, ec);
    if (ec)
        return filesystemFailure(ec);
    auto ancestor = shaderPath.lexically_normal().parent_path();
    auto prefix = ancestor.root_path();
    for (const auto& part : ancestor.relative_path())
    {
        prefix /= part;
        if (std::filesystem::is_symlink(prefix, ec))
        {
            ancestor = prefix.parent_path();
            break;
        }
        ec.clear();
    }
    while (!ancestor.empty() && !std::filesystem::exists(ancestor, ec))
        ancestor = ancestor.parent_path();
    if (ec)
        return filesystemFailure(ec);
    if (ancestor.empty())
        return {};

    git_repository* rawRepository = nullptr;
    const auto ancestorUtf8 = toUtf8(ancestor);
    const auto opened = git_repository_open_ext(&rawRepository, ancestorUtf8.c_str(), 0, nullptr);
    if (opened == GIT_ENOTFOUND)
        return {};
    if (opened < 0)
        return failure();
    GitPtr<git_repository, git_repository_free> repository(rawRepository, git_repository_free);
    if (git_repository_is_bare(repository.get()) || git_repository_workdir(repository.get()) == nullptr)
        return {};
    const auto root = std::filesystem::weakly_canonical(
        std::filesystem::path(reinterpret_cast<const char8_t*>(git_repository_workdir(repository.get()))), ec);
    if (ec)
        return filesystemFailure(ec);
    const auto relative = target.lexically_relative(root);
    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..")
        return {};
    // Once the target is known to remain inside the original worktree, discover
    // again at its resolved location so nested repositories are respected.
    auto resolvedAncestor = target.parent_path();
    while (!resolvedAncestor.empty() && !std::filesystem::exists(resolvedAncestor, ec))
        resolvedAncestor = resolvedAncestor.parent_path();
    if (ec)
        return filesystemFailure(ec);
    git_repository* rawResolved = nullptr;
    const auto resolvedUtf8 = toUtf8(resolvedAncestor);
    const auto resolvedStatus = git_repository_open_ext(&rawResolved, resolvedUtf8.c_str(), 0, nullptr);
    if (resolvedStatus < 0)
        return failure();
    GitPtr<git_repository, git_repository_free> resolved(rawResolved, git_repository_free);
    if (git_repository_is_bare(resolved.get()) || git_repository_workdir(resolved.get()) == nullptr)
        return {};
    const auto resolvedRoot = std::filesystem::weakly_canonical(
        std::filesystem::path(reinterpret_cast<const char8_t*>(git_repository_workdir(resolved.get()))), ec);
    if (ec)
        return filesystemFailure(ec);
    const auto resolvedRelative = target.lexically_relative(resolvedRoot);
    if (resolvedRelative.empty() || resolvedRelative.is_absolute() || *resolvedRelative.begin() == "..")
        return {};
    repository = std::move(resolved);
    const auto path = toUtf8(resolvedRelative);
    Baseline result;
    result.repository = toUtf8(resolvedRoot);
    result.path = path;

    git_reference* rawReference = nullptr;
    const auto headStatus = git_repository_head(&rawReference, repository.get());
    GitPtr<git_reference, git_reference_free> reference(rawReference, git_reference_free);
    if (headStatus != 0 && headStatus != GIT_EUNBORNBRANCH)
        return failure();
    git_object* rawHead = nullptr;
    if (reference && git_reference_peel(&rawHead, reference.get(), GIT_OBJECT_COMMIT) < 0)
        return failure();
    GitPtr<git_object, git_object_free> head(rawHead, git_object_free);
    if (head)
    {
        char id[GIT_OID_HEXSZ + 1] {};
        git_oid_tostr(id, sizeof(id), git_object_id(head.get()));
        result.head = id;
        if (cached != nullptr && cached->status == BaselineStatus::Committed &&
            cached->repository == result.repository && cached->path == result.path && cached->head == result.head)
            return *cached;
        git_tree* rawTree = nullptr;
        if (git_commit_tree(&rawTree, reinterpret_cast<git_commit*>(head.get())) < 0)
            return failure();
        GitPtr<git_tree, git_tree_free> tree(rawTree, git_tree_free);
        for (auto position = path.find('/'); position != std::string::npos;
             position = path.find('/', position + 1))
        {
            git_tree_entry* rawParent = nullptr;
            const auto treePrefix = path.substr(0, position);
            const auto parentStatus = git_tree_entry_bypath(&rawParent, tree.get(), treePrefix.c_str());
            GitPtr<git_tree_entry, git_tree_entry_free> parent(rawParent, git_tree_entry_free);
            if (parentStatus != 0 && parentStatus != GIT_ENOTFOUND)
                return failure();
            if (parent && git_tree_entry_type(parent.get()) != GIT_OBJECT_TREE)
                return result;
        }
        git_tree_entry* rawEntry = nullptr;
        const auto entryStatus = git_tree_entry_bypath(&rawEntry, tree.get(), path.c_str());
        if (entryStatus != 0 && entryStatus != GIT_ENOTFOUND)
            return failure();
        GitPtr<git_tree_entry, git_tree_entry_free> entry(rawEntry, git_tree_entry_free);
        if (entry)
        {
            if (git_tree_entry_type(entry.get()) != GIT_OBJECT_BLOB ||
                git_tree_entry_filemode(entry.get()) == GIT_FILEMODE_LINK)
                return result;
            git_blob* rawBlob = nullptr;
            if (git_blob_lookup(&rawBlob, repository.get(), git_tree_entry_id(entry.get())) < 0)
                return failure();
            GitPtr<git_blob, git_blob_free> blob(rawBlob, git_blob_free);
            if (git_blob_is_binary(blob.get()))
                return result;
            const auto size = git_blob_rawsize(blob.get());
            if (size > 0)
                result.text.assign(static_cast<const char*>(git_blob_rawcontent(blob.get())),
                    static_cast<std::size_t>(size));
            result.status = BaselineStatus::Committed;
            return result;
        }
    }
    git_index* rawIndex = nullptr;
    if (git_repository_index(&rawIndex, repository.get()) < 0)
        return failure();
    GitPtr<git_index, git_index_free> index(rawIndex, git_index_free);
    if (git_index_get_bypath(index.get(), path.c_str(), 0) == nullptr)
    {
        int ignored = 0;
        if (git_ignore_path_is_ignored(&ignored, repository.get(), path.c_str()) < 0)
            return failure();
        if (ignored)
            return result;
    }
    result.status = BaselineStatus::NewFile;
    return result;
}

}
