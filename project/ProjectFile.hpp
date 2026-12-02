#pragma once

#include "Project.hpp"

#include <filesystem>
#include <string>
#include <vector>

Project loadProject(const std::filesystem::path& path, std::vector<std::string>& warnings);
void saveProject(const std::filesystem::path& path, const Project& project);
