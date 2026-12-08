#pragma once

#include <array>

#include <imgui.h>

#include "project/Project.hpp"

#include "Workspace.hpp"


namespace ui
{
void drawChannelCards(
    std::array<project::ProjectChannel, 4>& channels,
    const project::Project& project,
    project::SourceId consumer,
    const WorkspaceFrame& frame,
    ImVec2 size
);

} // namespace ui
