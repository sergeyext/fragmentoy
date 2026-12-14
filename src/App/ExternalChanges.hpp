#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include "App/ExternalChangesAction.h"
#include "App/ExternalChangesDecision.h"
#include "App/ProjectSession.hpp"
#include "Project/FileRevision.hpp"
#include "Project/SourceId.h"


namespace Ftoy::App
{
// Main-thread state. Worker observations and project saved snapshots are separate.
class ExternalChanges
{
public:
    explicit ExternalChanges(ProjectSession& session);
    bool synchronize();
    void submit(std::vector<Project::FileRevision> files);
    [[nodiscard]] bool hasPending() const;
    [[nodiscard]] const std::vector<Project::FileRevision>& getAcknowledged() const;
    [[nodiscard]] std::vector<Project::FileRevision> getChanges() const;
    [[nodiscard]] std::optional<Project::SourceId> sourceIdForPath(const std::filesystem::path& path) const;
    [[nodiscard]] bool hasConflict(const std::vector<Project::FileRevision>& changes) const;
    [[nodiscard]] ExternalChangesAction getAction(
        bool automatic, ExternalChangesDecision decision, bool warned) const;
    void acknowledge();
    void fail();
    void discardPending();

private:
    ProjectSession& session;
    std::uint64_t sessionGeneration;
    std::vector<Project::FileRevision> acknowledged;
    std::optional<std::vector<Project::FileRevision>> pending;
    std::optional<std::vector<Project::FileRevision>> failed;
};
}
