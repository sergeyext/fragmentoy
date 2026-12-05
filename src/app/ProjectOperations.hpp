#pragma once

#include <filesystem>

namespace app
{
class ProjectSession;
void openProject(ProjectSession& session, const std::filesystem::path& path, bool discardUnsaved,
    bool requireAbsolute = true);
void saveProject(ProjectSession& session, const std::filesystem::path& path = {}, bool requireAbsolute = true);
} // namespace app
