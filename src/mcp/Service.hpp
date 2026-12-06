#pragma once

#include <functional>
#include <memory>
#include <string>
#include <thread>

#include <cxxmcp/server/http_transport.hpp>
#include <cxxmcp/server/server.hpp>

#include "OptionalTool.hpp"


namespace mcp
{
class Dispatcher;
class Service
{
public:
    using AppImageHandler = std::function<core::Result<protocol::ToolResult>(
        const server::ToolContext&, const std::function<bool()>&)>;
    Service(int port, const std::string& token, Dispatcher& dispatcher,
        AppImageHandler appImageHandler = {}, bool appImageEnabled = false);
    // Returns an empty string on success; availability has changed even if notification fails.
    [[nodiscard]] std::string setAppImageEnabled(bool enabled);
    ~Service();
    void stop();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

private:
    Dispatcher& dispatcher;
    OptionalTool appImagePolicy;
    bool appImageRegistered = false;
    std::unique_ptr<server::Server> server;
    server::HttpTransport* transport = nullptr; // Owned by server and valid until its destruction.
    std::thread worker;
};
} // namespace mcp
