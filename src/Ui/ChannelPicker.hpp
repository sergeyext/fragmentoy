#pragma once

#include <array>

#include <imgui.h>

#include "Project/Project.hpp"

#include "Workspace.hpp"


namespace Ftoy::Ui
{
void drawChannelCards(
    std::array<Project::ProjectChannel, 4>& channels,
    const Project::Project& project,
    Project::SourceId consumer,
    const WorkspaceFrame& frame,
    ImVec2 size
);

} // namespace Ftoy::Ui
