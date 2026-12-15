#include <cstdlib>
#include <exception>
#include <iostream>

#include "App/Application.hpp"
#include "App/CommandLine.hpp"


int main(int argc, char* argv[])
{
    try
    {
        const auto arguments = Ftoy::App::parseCommandLine(argc, argv);
        const auto* token = std::getenv("FRAGMENTOY_MCP_TOKEN");
        Ftoy::App::runApplication(arguments.projectPath ? arguments.projectPath->c_str() : nullptr,
            arguments.mcpEnabled, arguments.mcpPort, token == nullptr ? "" : token, arguments.spirvOverride);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
