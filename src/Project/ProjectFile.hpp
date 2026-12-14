#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Project.hpp"
#include "FileRevision.hpp"


namespace Ftoy::Project
{
Project loadProject(const std::filesystem::path& path, std::vector<std::string>& warnings,
    std::vector<FileRevision>* revisions = nullptr);
std::string serializeProjectSnapshot(const Project& project);
void saveProject(const std::filesystem::path& path, const Project& project,
    std::vector<FileRevision>* revisions = nullptr);

} // namespace Ftoy::Project
