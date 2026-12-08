#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Project.hpp"


namespace Project
{
Project loadProject(const std::filesystem::path& path, std::vector<std::string>& warnings);
std::string serializeProjectSnapshot(const Project& project);
void saveProject(const std::filesystem::path& path, const Project& project);

} // namespace Project
