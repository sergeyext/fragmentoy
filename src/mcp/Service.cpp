#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>

#include <cxxmcp/server/http_transport.hpp>

#include "Service.hpp"


namespace mcp
{
Service::Service(const int port, const std::string& token)
{
    if (token.empty())
        throw std::invalid_argument("FRAGMENTOY_MCP_TOKEN must be set when MCP is enabled");
    server::HttpTransportOptions options;
    options.listen_host = "127.0.0.1";
    options.listen_port = port;
    options.path = "/mcp";
    options.allowed_hosts = {"127.0.0.1:" + std::to_string(port)};
    // Origin headers are rejected; native MCP clients need not send one.
    options.allowed_origins = {"fragmentoy://no-browser-origin"};
    options.required_bearer_token = token;
    protocol::ToolDefinition smoke;
    smoke.name = "fragmentoy_status";
    smoke.description = "Check that Fragmentoy is running";
    smoke.input_schema = {{"type", "object"}};
    auto http = std::make_unique<server::HttpTransport>(std::move(options));
    transport = http.get();
    auto result = server::ServerBuilder()
        .name("Fragmentoy")
        .version("1.0")
        .with_transport(std::move(http))
        .add_tool(std::move(smoke), [](const server::ToolContext&) -> core::Result<protocol::ToolResult>
        {
            return protocol::ToolResult::text("Fragmentoy is running");
        })
        .build();
    if (!result)
        throw std::runtime_error("Cannot initialize MCP server: " + result.error().message);
    server = std::move(*result);
    worker = std::thread([this]
    {
        const auto started = server->start();
        if (!started)
            std::cerr << "MCP server failed: " << started.error().message << '\n';
    });
}

Service::~Service()
{
    stop();
}

void Service::stop()
{
    if (worker.joinable())
    {
        // The SDK stop can precede listen; wait for bind success or failure first.
        transport->wait_until_ready();
        server->stop();
        worker.join();
    }
}
} // namespace mcp
