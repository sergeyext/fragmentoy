#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace project { struct Project; }

namespace app
{
class ProjectSession;
void openProject(ProjectSession& session, const std::filesystem::path& path, bool discardUnsaved,
    bool requireAbsolute = true);
void reloadProject(ProjectSession& session, bool discardUnsaved);
void saveProject(ProjectSession& session, const std::filesystem::path& path = {}, bool requireAbsolute = true);
int setShaderSource(project::Project& project, std::string_view pass, std::string code);
void removeBuffer(project::Project& project, int index);
void removeCubeA(project::Project& project);
} // namespace app
