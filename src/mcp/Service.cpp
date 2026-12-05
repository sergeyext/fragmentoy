#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>

#include <cxxmcp/server/http_transport.hpp>

#include "Dispatcher.hpp"
#include "Service.hpp"


namespace mcp
{
Service::Service(const int port, const std::string& token, Dispatcher& dispatcher) : dispatcher(dispatcher)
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
    smoke.input_schema = {{"type", "object"}, {"additionalProperties", false}};
    protocol::ToolDefinition open;
    open.name = "open_project";
    open.description = "Open an absolute project path";
    open.input_schema = {{"type", "object"}, {"properties", {{"path", {{"type", "string"}}},
        {"discard_unsaved", {{"type", "boolean"}}}}}, {"required", {"path"}}, {"additionalProperties", false}};
    protocol::ToolDefinition save;
    save.name = "save_project";
    save.description = "Save the project, optionally to an absolute path";
    save.input_schema = {{"type", "object"}, {"properties", {{"path", {{"type", "string"}}}}},
        {"additionalProperties", false}};
    const auto dispatch = [&dispatcher](Command command, const server::ToolContext& context)
    {
        const auto token = context.cancellation;
        return dispatcher.submit(std::move(command), std::chrono::seconds(5),
            [token] { return token.cancelled(); });
    };
    const auto projectResult = [](DispatchResult result)
    {
        if (!result.error.empty())
            return protocol::ToolResult::error_text(std::move(result.error));
        protocol::Json state = {{"success", true}, {"path", result.path}, {"dirty", result.dirty}};
        auto response = protocol::ToolResult::text(state.dump());
        response.structured_content = std::move(state);
        return response;
    };
    auto http = std::make_unique<server::HttpTransport>(std::move(options));
    transport = http.get();
    auto result = server::ServerBuilder()
        .name("Fragmentoy")
        .version("1.0")
        .with_transport(std::move(http))
        .add_tool(std::move(smoke), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            if (!context.arguments.is_object() || !context.arguments.empty())
                return protocol::ToolResult::error_text("fragmentoy_status takes no arguments");
            auto result = dispatch(Command::Status, context);
            if (!result.error.empty())
                return protocol::ToolResult::error_text(std::move(result.error));
            return protocol::ToolResult::text(std::move(result.value));
        })
        .add_tool(std::move(open), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || !args.contains("path") || !args["path"].is_string() ||
                (args.contains("discard_unsaved") && !args["discard_unsaved"].is_boolean()) ||
                args.size() > (args.contains("discard_unsaved") ? 2U : 1U))
                return protocol::ToolResult::error_text("Expected path string and optional discard_unsaved boolean");
            Command command = Command::Open;
            command.path = args["path"].get<std::string>();
            if (command.path.empty() || command.path.find('\0') != std::string::npos)
                return protocol::ToolResult::error_text("Project path must be a nonempty absolute UTF-8 path");
            command.discardUnsaved = args.value("discard_unsaved", false);
            return projectResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(save), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || args.size() > 1 || (args.size() == 1 &&
                (!args.contains("path") || !args["path"].is_string())))
                return protocol::ToolResult::error_text("Expected optional path string");
            Command command = Command::Save;
            if (args.contains("path"))
            {
                command.path = args["path"].get<std::string>();
                if (command.path.empty() || command.path.find('\0') != std::string::npos)
                    return protocol::ToolResult::error_text("Project path must be a nonempty absolute UTF-8 path");
            }
            return projectResult(dispatch(std::move(command), context));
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
        dispatcher.shutdown();
        // The SDK stop can precede listen; wait for bind success or failure first.
        transport->wait_until_ready();
        server->stop();
        worker.join();
    }
}
} // namespace mcp
