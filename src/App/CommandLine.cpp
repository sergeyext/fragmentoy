#include <stdexcept>
#include <string>

#include <cxxopts.hpp>

#include "CommandLine.hpp"


namespace Ftoy::App
{
CommandLine parseCommandLine(const int argc, const char* const* argv)
{
    auto options = cxxopts::Options("fragmentoy");
    options.add_options()
        ("mcp", "Enable the MCP server")
        ("mcp-port", "MCP server port", cxxopts::value<int>()->default_value("8765"))
        ("project", "Project path", cxxopts::value<std::string>())
        ("spirv", "Enable SPIR-V compilation for this launch")
        ("no-spirv", "Disable SPIR-V compilation for this launch");
    options.parse_positional({"project"});
    const auto arguments = options.parse(argc, argv);
    if (!arguments.unmatched().empty())
        throw std::invalid_argument("Unknown or repeated argument: " + arguments.unmatched().front());
    if (arguments.count("spirv") && arguments.count("no-spirv"))
        throw std::invalid_argument("--spirv and --no-spirv cannot be used together");
    CommandLine result;
    result.mcpEnabled = arguments["mcp"].as<bool>();
    result.mcpPort = arguments["mcp-port"].as<int>();
    if (result.mcpPort < 1 || result.mcpPort > 65535)
        throw std::invalid_argument("Invalid MCP port");
    if (arguments.count("project"))
        result.projectPath = arguments["project"].as<std::string>();
    if (arguments.count("spirv"))
        result.spirvOverride = true;
    else if (arguments.count("no-spirv"))
        result.spirvOverride = false;
    return result;
}
}
