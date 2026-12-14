#include <algorithm>
#include <utility>

#include "Project/ProjectPaths.hpp"

#include "ExternalChanges.hpp"


namespace Ftoy::App
{
ExternalChanges::ExternalChanges(ProjectSession& session)
    : session(session), sessionGeneration(session.getFileRevisionGeneration()), acknowledged(session.getFileRevisions())
{
}

bool ExternalChanges::synchronize()
{
    if (sessionGeneration == session.getFileRevisionGeneration())
        return false;
    sessionGeneration = session.getFileRevisionGeneration();
    acknowledged = session.getFileRevisions();
    pending.reset();
    failed.reset();
    return true;
}

void ExternalChanges::submit(std::vector<Project::FileRevision> files)
{
    if (failed && *failed == files)
        return;
    pending = std::move(files);
}

bool ExternalChanges::hasPending() const
{
    return pending.has_value();
}

const std::vector<Project::FileRevision>& ExternalChanges::getAcknowledged() const
{
    return acknowledged;
}

std::vector<Project::FileRevision> ExternalChanges::getChanges() const
{
    auto result = std::vector<Project::FileRevision> {};
    if (!pending)
        return result;
    for (const auto& file : *pending)
    {
        const auto previous = std::ranges::find_if(acknowledged,
            [&](const auto& item) { return item.path == file.path; });
        if (previous == acknowledged.end() || *previous != file)
            result.emplace_back(file);
    }
    return result;
}

std::optional<Project::SourceId> ExternalChanges::sourceIdForPath(const std::filesystem::path& path) const
{
    const auto& saved = session.getSavedProject();
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
    {
        const auto id = static_cast<Project::SourceId>(i);
        if (saved.getSource(id) != nullptr &&
            (session.getPath().parent_path() / Project::utf8Path(saved.getSourceFile(id))).lexically_normal() == path)
            return id;
    }
    return {};
}

bool ExternalChanges::hasConflict(const std::vector<Project::FileRevision>& changes) const
{
    for (const auto& file : changes)
    {
        if (file.path == session.getPath())
            return session.isDirty();
        const auto id = sourceIdForPath(file.path);
        if (!id || (file.contents && session.hasSourceConflict(*id, *file.contents)))
            return true;
    }
    return false;
}

ExternalChangesAction ExternalChanges::getAction(
    const bool automatic, const ExternalChangesDecision decision, const bool warned) const
{
    const auto changes = getChanges();
    if (changes.empty())
        return ExternalChangesAction::None;
    if (decision == ExternalChangesDecision::No)
        return ExternalChangesAction::Acknowledge;
    const auto conflict = hasConflict(changes);
    if (decision != ExternalChangesDecision::None)
        return conflict && !warned ? ExternalChangesAction::Confirm : ExternalChangesAction::Apply;
    return automatic && !conflict ? ExternalChangesAction::Apply : ExternalChangesAction::Confirm;
}

void ExternalChanges::acknowledge()
{
    if (pending)
        acknowledged = std::move(*pending);
    pending.reset();
    failed.reset();
}

void ExternalChanges::fail()
{
    failed = std::move(pending);
    pending.reset();
}

void ExternalChanges::discardPending()
{
    pending.reset();
}
}
