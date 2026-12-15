#pragma once

#include <optional>
#include <string>


namespace Ftoy::App
{
struct CommandLine
{
    bool mcpEnabled = false;
    int mcpPort = 8765;
    std::optional<std::string> projectPath;
    std::optional<bool> spirvOverride;
};

[[nodiscard]] CommandLine parseCommandLine(int argc, const char* const* argv);
}
