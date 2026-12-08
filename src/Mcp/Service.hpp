#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include <cxxmcp/server/http_transport.hpp>
#include <cxxmcp/server/server.hpp>

#include "OptionalTool.hpp"
#include "Dispatcher.hpp"


namespace Ftoy::Mcp
{
bool parseControlPassesArguments(const mcp::protocol::Json& arguments, Command& command, std::string& error);
bool parseControlChannelArguments(const mcp::protocol::Json& arguments, Command& command, std::string& error);
class Service
{
public:
    using AppImageHandler = std::function<mcp::core::Result<mcp::protocol::ToolResult>(
        const mcp::server::ToolContext&, const std::function<bool()>&)>;
    Service(int port, const std::string& token, Dispatcher& dispatcher,
        AppImageHandler appImageHandler = {}, bool appImageEnabled = false);
    void setAppImageEnabled(bool enabled);
    [[nodiscard]] bool hasStartupFailed() const;
    ~Service();
    void stop();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

private:
    Dispatcher& dispatcher;
    OptionalTool appImagePolicy;
    std::unique_ptr<mcp::server::Server> server;
    mcp::server::HttpTransport* transport = nullptr; // Owned by server and valid until its destruction.
    std::atomic<bool> startupFailed {false};
    std::thread worker;
};
} // namespace Ftoy::Mcp
