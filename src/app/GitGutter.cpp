#include <array>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "git/GitRepository.hpp"

#include "GitGutter.hpp"


namespace app
{

static std::optional<std::string_view> source(const project::Project& project, const std::size_t index)
{
    if (index == 0)
        return project.image.source;
    if (index == 5)
        return project.common ? std::optional<std::string_view>(*project.common) : std::nullopt;
    const auto& buffer = project.buffers[index - 1];
    return buffer ? std::optional<std::string_view>(buffer->source) : std::nullopt;
}

GitGutter::GitGutter(std::function<void()> beforeWork)
    : beforeWork(std::move(beforeWork)), worker([this](const std::stop_token stop) { run(stop); })
{
}

GitGutter::~GitGutter()
{
    worker.request_stop();
    changed.notify_all();
}

void GitGutter::reset()
{
    ++generation;
    snapshots = {};
    markers = {};
    projectPath.clear();
    projectKey.clear();
    nextPoll = {};
    std::lock_guard lock(mutex);
    jobs = {};
    results = {};
}

void GitGutter::schedule(const std::size_t index, const bool refresh)
{
    const auto& snapshot = snapshots[index];
    Job job { snapshot.path, snapshot.text, generation, snapshot.revision, ++nextSerial, refresh };
    latestSerial[index] = job.serial;
    {
        std::lock_guard lock(mutex);
        if (jobs[index] && jobs[index]->refresh)
            job.refresh = true;
        jobs[index] = std::move(job);
    }
    changed.notify_one();
}

void GitGutter::update(const std::filesystem::path& newProjectPath, const project::Project& project,
    const Clock::time_point now, const bool focused)
{
    if (projectKey != newProjectPath)
    {
        reset();
        projectKey = newProjectPath;
        if (!newProjectPath.empty())
        {
            std::error_code error;
            projectPath = std::filesystem::absolute(newProjectPath, error);
            if (error)
                projectPath.clear();
        }
    }
    const auto refresh = now >= nextPoll || (focused && !wasFocused);
    wasFocused = focused;
    if (refresh)
        nextPoll = now + std::chrono::seconds(1);
    constexpr std::array<std::size_t, 6> pathIndex { 0, 2, 3, 4, 5, 1 };
    for (std::size_t i = 0; i < snapshots.size(); ++i)
    {
        auto& snapshot = snapshots[i];
        const auto text = source(project, i);
        const auto active = !projectPath.empty() && text.has_value();
        const auto path = active ? (projectPath.parent_path() /
            std::filesystem::path(std::u8string(project.sourceFiles[pathIndex[i]].begin(),
                project.sourceFiles[pathIndex[i]].end()))).lexically_normal() : std::filesystem::path {};
        if (!active || !snapshot.active || snapshot.path != path)
        {
            if (snapshot.active || active)
            {
                ++snapshot.revision;
                markers[i].clear();
            }
            snapshot.active = active;
            snapshot.path = path;
            snapshot.text = active ? std::string(*text) : std::string {};
            snapshot.pending = active;
            snapshot.refreshNeeded = true;
            snapshot.due = now;
        }
        else if (snapshot.text != *text)
        {
            snapshot.text = *text;
            ++snapshot.revision;
            snapshot.pending = true;
            snapshot.due = now + std::chrono::milliseconds(150);
            markers[i].clear();
        }
        if (!snapshot.active)
            continue;
        if (refresh)
            snapshot.refreshNeeded = true;
        if (snapshot.pending && now >= snapshot.due)
        {
            schedule(i, snapshot.refreshNeeded);
            snapshot.pending = false;
            snapshot.refreshNeeded = false;
        }
        else if (snapshot.refreshNeeded && !snapshot.pending)
        {
            schedule(i, true);
            snapshot.refreshNeeded = false;
        }
    }
    std::lock_guard lock(mutex);
    for (std::size_t i = 0; i < results.size(); ++i)
    {
        auto result = std::move(results[i]);
        results[i].reset();
        if (result && snapshots[i].active && result->generation == generation &&
            result->revision == snapshots[i].revision && result->serial == latestSerial[i])
            markers[i] = std::move(result->markers);
    }
}

const GitMarkers& GitGutter::getMarkers() const
{
    return markers;
}

void GitGutter::waitForIdle()
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&]
    {
        if (busy)
            return false;
        for (const auto& job : jobs)
            if (job)
                return false;
        return true;
    });
}

void GitGutter::run(const std::stop_token stop)
{
    git::GitRepository repository;
    struct Cache
    {
        std::filesystem::path path;
        git::Baseline baseline;
    };
    std::array<Cache, 6> cache;
    while (!stop.stop_requested())
    {
        std::optional<Job> job;
        std::size_t index = 0;
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, stop, [&]
            {
                for (const auto& item : jobs)
                    if (item)
                        return true;
                return false;
            });
            if (stop.stop_requested())
                break;
            for (; index < jobs.size(); ++index)
                if (jobs[index])
                {
                    job = std::move(jobs[index]);
                    jobs[index].reset();
                    busy = true;
                    break;
                }
        }
        if (!job)
            continue;
        Result result { job->generation, job->revision, job->serial, {} };
        try
        {
            if (beforeWork)
                beforeWork();
            auto& item = cache[index];
            if (job->refresh || item.path != job->path)
            {
                item.path = job->path;
                item.baseline = repository.readBaseline(job->path, &item.baseline);
            }
            if (item.baseline.status == git::BaselineStatus::Committed ||
                item.baseline.status == git::BaselineStatus::NewFile)
            {
                auto diff = git::diffLines(item.baseline.text, job->text);
                if (diff.success)
                    result.markers = std::move(diff.changes);
            }
        }
        catch (...)
        {
            cache[index] = {};
        }
        {
            std::lock_guard lock(mutex);
            results[index] = std::move(result);
            busy = false;
        }
        changed.notify_all();
    }
}

}
