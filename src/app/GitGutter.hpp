#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "git/LineDiff.hpp"
#include "project/Project.hpp"


namespace app
{

using GitMarkers = std::array<std::vector<git::LineChange>, project::sourceCount>;

// All public methods run on the main thread.
class GitGutter
{
public:
    using Clock = std::chrono::steady_clock;
    explicit GitGutter(std::function<void()> beforeWork = {});
    ~GitGutter();
    GitGutter(const GitGutter&) = delete;
    GitGutter& operator=(const GitGutter&) = delete;

    void reset();
    void update(const std::filesystem::path& projectPath, const project::Project& project,
        Clock::time_point now, bool focused);
    void sourceEdited(project::SourceId id, std::string_view text, Clock::time_point now);
    [[nodiscard]] const GitMarkers& getMarkers() const;
    // Synchronization for deterministic CPU tests; never called from the frame loop.
    void waitForIdle();

private:
    struct Snapshot
    {
        std::filesystem::path path;
        std::string text;
        std::uint64_t revision = 0;
        Clock::time_point due {};
        bool active = false;
        bool pending = false;
        bool refreshNeeded = true;
    };
    struct Job
    {
        std::filesystem::path path;
        std::string text;
        std::uint64_t generation = 0;
        std::uint64_t revision = 0;
        std::uint64_t serial = 0;
        bool refresh = false;
    };
    struct Result
    {
        std::uint64_t generation = 0;
        std::uint64_t revision = 0;
        std::uint64_t serial = 0;
        std::vector<git::LineChange> markers;
    };

    void run(const std::stop_token& stop);
    void schedule(std::size_t index, bool refresh);

    std::array<Snapshot, project::sourceCount> snapshots;
    GitMarkers markers;
    std::filesystem::path projectPath;
    std::filesystem::path projectKey;
    std::uint64_t generation = 0;
    std::uint64_t nextSerial = 0;
    std::array<std::uint64_t, project::sourceCount> latestSerial {};
    Clock::time_point nextPoll {};
    bool wasFocused = false;
    std::mutex mutex;
    std::condition_variable_any changed;
    std::array<std::optional<Job>, project::sourceCount> jobs;
    std::array<std::optional<Result>, project::sourceCount> results;
    std::function<void()> beforeWork;
    bool busy = false;
    std::jthread worker;
};

}
