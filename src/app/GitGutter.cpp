#include <algorithm>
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
    if (index == 6)
        return project.cubeA ? std::optional<std::string_view>(project.cubeA->source) : std::nullopt;
    if (index == 7)
        return project.sound ? std::optional<std::string_view>(project.sound->source) : std::nullopt;
    const auto& buffer = project.buffers[index - 1];
    return buffer ? std::optional<std::string_view>(buffer->source) : std::nullopt;
}

static void remapMarkers(std::vector<git::LineChange>& markers, const std::string_view before,
    const std::string_view after)
{
    auto prefix = std::size_t{0};
    while (prefix < before.size() && prefix < after.size() && before[prefix] == after[prefix])
        ++prefix;
    auto suffix = std::size_t{0};
    while (suffix < before.size() && suffix < after.size() &&
        before[before.size() - suffix - 1] == after[after.size() - suffix - 1])
        ++suffix;
    // Overlapping matches make the edit location ambiguous (for example,
    // inserting one of several identical lines). Invalidate the overlap.
    prefix = std::min(prefix, std::min(before.size(), after.size()) - suffix);
    const auto oldChanged = before.substr(prefix, before.size() - prefix - suffix);
    const auto newChanged = after.substr(prefix, after.size() - prefix - suffix);
    if (oldChanged.find('\n') == std::string_view::npos && newChanged.find('\n') == std::string_view::npos)
        return;

    const auto oldCount = git::logicalLineCount(before);
    const auto newCount = git::logicalLineCount(after);
    const auto lines = [](const std::string_view text, const std::size_t count)
    {
        auto result = std::vector<std::string_view>{};
        result.reserve(count);
        auto start = std::size_t{0};
        while (result.size() < count)
        {
            auto end = text.find('\n', start);
            if (end == std::string_view::npos)
                end = text.size();
            auto lineEnd = end;
            if (end < text.size() && lineEnd > start && text[lineEnd - 1] == '\r')
                --lineEnd;
            result.emplace_back(text.substr(start, lineEnd - start));
            start = end < text.size() ? end + 1 : end;
        }
        return result;
    };
    const auto oldLines = lines(before, oldCount);
    const auto newLines = lines(after, newCount);
    auto commonFirst = std::size_t{0};
    while (commonFirst < oldCount && commonFirst < newCount && oldLines[commonFirst] == newLines[commonFirst])
        ++commonFirst;
    auto commonLast = std::size_t{0};
    while (commonLast < oldCount && commonLast < newCount &&
        oldLines[oldCount - commonLast - 1] == newLines[newCount - commonLast - 1])
        ++commonLast;
    // Overlapping matches represent ambiguous placement among identical lines.
    const auto first = std::min(commonFirst, oldCount - commonLast);
    const auto end = std::max(commonFirst, oldCount - commonLast);
    const auto translate = [oldCount, newCount](const std::size_t line)
    {
        return newCount >= oldCount ? line + (newCount - oldCount) : line - (oldCount - newCount);
    };
    auto retained = std::vector<git::LineChange>{};
    for (const auto& marker : markers)
    {
        if (marker.kind == git::LineChangeKind::Deleted)
        {
            if (marker.firstLine < first)
                retained.emplace_back(marker);
            else if (marker.firstLine > end && marker.firstLine + newCount >= oldCount)
                retained.emplace_back(marker.kind, translate(marker.firstLine), marker.count);
            continue;
        }
        const auto markerEnd = marker.firstLine + marker.count;
        const auto prefixEnd = std::min(markerEnd, first);
        if (marker.firstLine < prefixEnd)
            retained.emplace_back(marker.kind, marker.firstLine, prefixEnd - marker.firstLine);
        const auto suffixStart = std::max(marker.firstLine, end);
        if (suffixStart < markerEnd && suffixStart + newCount >= oldCount)
            retained.emplace_back(marker.kind, translate(suffixStart), markerEnd - suffixStart);
    }
    std::ranges::stable_sort(retained, {}, &git::LineChange::firstLine);
    markers = std::move(retained);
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
    constexpr std::array<std::size_t, 8> pathIndex { 0, 2, 3, 4, 5, 1, 6, 7 };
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
            sourceEdited(i, *text, now);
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

void GitGutter::sourceEdited(const std::size_t index, const std::string_view text, const Clock::time_point now)
{
    if (index >= snapshots.size())
        return;
    auto& snapshot = snapshots[index];
    if (!snapshot.active || snapshot.text == text)
        return;
    remapMarkers(markers[index], snapshot.text, text);
    snapshot.text = text;
    ++snapshot.revision;
    snapshot.pending = true;
    snapshot.due = now + std::chrono::milliseconds(150);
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
    std::array<Cache, 8> cache;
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
