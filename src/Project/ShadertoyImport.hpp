#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Project.hpp"


namespace Ftoy::Project
{
struct ShadertoyAsset
{
    std::string id;
    ChannelSource source;
    std::string extension {};
};

struct ShadertoyImport
{
    Project project;
    std::vector<std::string> warnings;
};

struct ShadertoyExport
{
    std::string json;
    std::vector<std::string> warnings;
};

// Throws on invalid interchange; no shader compilation or filesystem access occurs.
ShadertoyImport importShadertoy(std::string_view json, std::span<const ShadertoyAsset> catalog);
ShadertoyExport exportShadertoy(const Project& project, std::span<const ShadertoyAsset> catalog);
}
