#include <chrono>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "ProjectFileWatcher.hpp"


namespace Ftoy::App
{
static constexpr auto pollInterval = std::chrono::milliseconds(500);

std::optional<Project::FileRevision> readFileRevision(const std::filesystem::path& path)
{
    auto file = std::ifstream(path, std::ios::binary);
    if (!file)
    {
        auto error = std::error_code {};
        const auto exists = std::filesystem::exists(path, error);
        if (!error && !exists)
            return Project::FileRevision { path, std::nullopt };
        return {};
    }
    auto contents = std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad())
        return {};
    return Project::FileRevision { path, std::move(contents) };
}

FileRevisionTracker::FileRevisionTracker(std::vector<Project::FileRevision> baseline)
    : published(std::move(baseline)), previous(published)
{
}

std::optional<std::vector<Project::FileRevision>> FileRevisionTracker::observe(std::vector<Project::FileRevision> files)
{
    if (files == previous && files != published)
    {
        published = files;
        return files;
    }
    previous = std::move(files);
    return {};
}

ProjectFileWatcher::ProjectFileWatcher()
    : worker([this](const std::stop_token& stop) { run(stop); })
{
}

ProjectFileWatcher::~ProjectFileWatcher()
{
    worker.request_stop();
    changed.notify_all();
}

std::uint64_t ProjectFileWatcher::setFiles(std::vector<Project::FileRevision> revisions)
{
    auto lock = std::lock_guard(mutex);
    baseline = std::move(revisions);
    pending.reset();
    ++generation;
    changed.notify_all();
    return generation;
}

std::optional<FileRevisionBatch> ProjectFileWatcher::takeChanges()
{
    auto lock = std::lock_guard(mutex);
    return std::exchange(pending, std::nullopt);
}

void ProjectFileWatcher::run(const std::stop_token& stop)
{
    auto lock = std::unique_lock(mutex);
    auto activeGeneration = std::uint64_t { 0 };
    auto tracker = FileRevisionTracker({});
    auto paths = std::vector<std::filesystem::path> {};
    while (!stop.stop_requested())
    {
        if (generation != activeGeneration)
        {
            activeGeneration = generation;
            tracker = FileRevisionTracker(baseline);
            paths.clear();
            for (const auto& revision : baseline)
                paths.emplace_back(revision.path);
        }
        if (paths.empty())
        {
            changed.wait(lock, stop, [this, activeGeneration] { return generation != activeGeneration; });
            continue;
        }
        if (changed.wait_for(lock, stop, pollInterval,
            [this, activeGeneration] { return generation != activeGeneration; }))
            continue;
        if (stop.stop_requested())
            break;
        lock.unlock();
        auto files = std::vector<Project::FileRevision> {};
        files.reserve(paths.size());
        auto readable = true;
        for (const auto& path : paths)
        {
            auto revision = readFileRevision(path);
            if (!revision)
            {
                readable = false;
                break;
            }
            files.emplace_back(std::move(*revision));
        }
        auto result = readable ? tracker.observe(std::move(files)) : std::nullopt;
        lock.lock();
        if (result && generation == activeGeneration)
            pending = FileRevisionBatch { activeGeneration, std::move(*result) };
    }
}
}
