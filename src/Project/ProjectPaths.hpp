#pragma once

#include <filesystem>
#include <string>

#include "Project/Project.hpp"


namespace Ftoy::Project
{
std::filesystem::path utf8Path(const std::string& value);
std::string pathUtf8(const std::filesystem::path& path);
void rebasePaths(Project& project, const std::filesystem::path& oldPath, const std::filesystem::path& newPath);

} // namespace Ftoy::Project
