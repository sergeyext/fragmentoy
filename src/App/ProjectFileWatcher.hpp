#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Project/FileRevision.hpp"


namespace Ftoy::App
{
struct FileRevisionBatch
{
    std::uint64_t generation = 0;
    std::vector<Project::FileRevision> files;
};

// Reads exact bytes, including for files replaced atomically at the same path.
[[nodiscard]] std::optional<Project::FileRevision> readFileRevision(const std::filesystem::path& path);

// A revision must be observed twice consecutively before it is published.
class FileRevisionTracker
{
public:
    explicit FileRevisionTracker(std::vector<Project::FileRevision> baseline);
    [[nodiscard]] std::optional<std::vector<Project::FileRevision>> observe(std::vector<Project::FileRevision> files);

private:
    std::vector<Project::FileRevision> published;
    std::vector<Project::FileRevision> previous;
};

// Public methods run on the main thread. Only the worker reads watched files.
class ProjectFileWatcher
{
public:
    ProjectFileWatcher();
    ~ProjectFileWatcher();
    ProjectFileWatcher(const ProjectFileWatcher&) = delete;
    ProjectFileWatcher& operator=(const ProjectFileWatcher&) = delete;

    std::uint64_t setFiles(std::vector<Project::FileRevision> revisions);
    [[nodiscard]] std::optional<FileRevisionBatch> takeChanges();

private:
    void run(const std::stop_token& stop);

    std::mutex mutex;
    std::condition_variable_any changed;
    std::uint64_t generation = 0;
    std::vector<Project::FileRevision> baseline;
    std::optional<FileRevisionBatch> pending;
    std::jthread worker;
};
}
