#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

#include <cxxopts.hpp>

#include "App/Application.hpp"


int main(int argc, char* argv[])
{
    try
    {
        auto options = cxxopts::Options("fragmentoy");
        options.add_options()
            ("mcp", "Enable the MCP server")
            ("mcp-port", "MCP server port", cxxopts::value<int>()->default_value("8765"))
            ("project", "Project path", cxxopts::value<std::string>());
        options.parse_positional({"project"});
        const auto arguments = options.parse(argc, argv);
        if (!arguments.unmatched().empty())
            throw std::invalid_argument("Unknown or repeated argument: " + arguments.unmatched().front());
        const auto port = arguments["mcp-port"].as<int>();
        if (port < 1 || port > 65535)
            throw std::invalid_argument("Invalid MCP port");
        const auto projectPath = arguments.count("project") != 0
            ? arguments["project"].as<std::string>() : std::string();
        const auto* token = std::getenv("FRAGMENTOY_MCP_TOKEN");
        Ftoy::App::runApplication(arguments.count("project") != 0 ? projectPath.c_str() : nullptr,
            arguments["mcp"].as<bool>(), port, token == nullptr ? "" : token);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
