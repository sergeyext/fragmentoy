#include <charconv>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include "app/Application.hpp"


int main(int argc, char* argv[])
{
    try
    {
        bool enabled = false;
        int port = 8765;
        const char* projectPath = nullptr;
        for (int i = 1; i < argc; ++i)
        {
            const std::string_view argument(argv[i]);
            if (argument == "--mcp")
                enabled = true;
            else if (argument == "--mcp-port")
            {
                if (++i == argc)
                    throw std::invalid_argument("--mcp-port requires a port number");
                const std::string_view value(argv[i]);
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), port);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || port < 1 || port > 65535)
                    throw std::invalid_argument("Invalid MCP port");
            }
            else if (argument.starts_with("--") || projectPath != nullptr)
                throw std::invalid_argument("Unknown or repeated argument: " + std::string(argument));
            else
                projectPath = argv[i];
        }
        const char* token = enabled ? std::getenv("FRAGMENTOY_MCP_TOKEN") : nullptr;
        app::runApplication(projectPath, enabled ? port : 0, token == nullptr ? "" : token);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
