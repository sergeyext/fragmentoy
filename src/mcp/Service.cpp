#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <cxxmcp/server/http_transport.hpp>

#include "BufferImage.hpp"
#include "Dispatcher.hpp"
#include "Service.hpp"


namespace mcp
{
bool parseControlPassesArguments(const protocol::Json& arguments, Command& command, std::string& error)
{
    if (!arguments.is_object() || arguments.size() > 2 ||
        (arguments.contains("action") && !arguments["action"].is_string()) ||
        (arguments.contains("pass") && !arguments["pass"].is_string()) ||
        arguments.size() != static_cast<std::size_t>(arguments.contains("action")) +
            static_cast<std::size_t>(arguments.contains("pass")))
    {
        error = "Expected optional action and pass strings";
        return false;
    }
    const auto action = arguments.value("action", std::string("list"));
    if (action == "list") command.passAction = Command::PassAction::List;
    else if (action == "add") command.passAction = Command::PassAction::Add;
    else if (action == "remove") command.passAction = Command::PassAction::Remove;
    else
    {
        error = "Action must be list, add or remove";
        return false;
    }
    if ((command.passAction == Command::PassAction::List) == arguments.contains("pass"))
    {
        error = "Pass is required for add or remove and forbidden for list";
        return false;
    }
    command.pass.clear();
    if (arguments.contains("pass"))
    {
        command.pass = arguments["pass"].get<std::string>();
        constexpr std::array<std::string_view, 7> names {
            "image", "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA"};
        if (std::ranges::find(names, command.pass) == names.end())
        {
            error = "Unknown pass";
            return false;
        }
    }
    return true;
}

static protocol::ToolResult imageResult(DispatchResult result)
{
    if (!result.error.empty())
        return protocol::ToolResult::error_text(std::move(result.error));
    std::string encoded, error;
    try
    {
        if (!encodeBufferImage(result.image, encoded, error))
            return protocol::ToolResult::error_text(std::move(error));
    }
    catch (const std::exception&)
    {
        return protocol::ToolResult::error_text("Cannot allocate PNG response");
    }
    protocol::ToolResult response;
    response.content.emplace_back(protocol::ContentBlock::image(std::move(encoded), "image/png"));
    response.is_error = false;
    return response;
}

Service::Service(const int port, const std::string& token, Dispatcher& dispatcher,
    AppImageHandler appImageHandler, const bool appImageEnabled) : dispatcher(dispatcher)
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
    // Limit teardown delay when a client leaves an HTTP request incomplete.
    options.read_timeout = std::chrono::seconds(2);
    protocol::ToolDefinition smoke;
    smoke.name = "fragmentoy_status";
    smoke.description = "Check that Fragmentoy is running";
    smoke.input_schema = {{"type", "object"}, {"additionalProperties", false}};
    protocol::ToolDefinition open;
    open.name = "open_project";
    open.description = "Open an absolute project path";
    open.input_schema = {{"type", "object"}, {"properties", {{"path", {{"type", "string"}}},
        {"discard_unsaved", {{"type", "boolean"}}}}}, {"required", {"path"}}, {"additionalProperties", false}};
    protocol::ToolDefinition reload;
    reload.name = "reload_project";
    reload.description = "Reload the current project and its shader files";
    reload.input_schema = {{"type", "object"}, {"properties", {{"discard_unsaved", {{"type", "boolean"}}}}},
        {"additionalProperties", false}};
    protocol::ToolDefinition save;
    save.name = "save_project";
    save.description = "Save the project, optionally to an absolute path";
    save.input_schema = {{"type", "object"}, {"properties", {{"path", {{"type", "string"}}}}},
        {"additionalProperties", false}};
    protocol::ToolDefinition getProject;
    getProject.name = "get_project";
    getProject.description = "Read the authored project, including unsaved changes";
    getProject.input_schema = {{"type", "object"}, {"additionalProperties", false}};
    protocol::ToolDefinition setShader;
    setShader.name = "set_shader_code";
    setShader.description = "Replace the source of an existing shader pass";
    setShader.input_schema = {{"type", "object"}, {"properties", {{"pass", {{"type", "string"},
        {"enum", {"image", "bufferA", "bufferB", "bufferC", "bufferD", "common", "cubeA"}}}},
        {"code", {{"type", "string"}}}}}, {"required", {"pass", "code"}}, {"additionalProperties", false}};
    protocol::ToolDefinition controlPasses;
    controlPasses.name = "control_passes";
    controlPasses.description = "List, add or remove project passes";
    controlPasses.input_schema = {{"type", "object"}, {"properties", {
        {"action", {{"type", "string"}, {"enum", {"list", "add", "remove"}}, {"default", "list"}}},
        {"pass", {{"type", "string"}, {"enum", {"image", "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA"}}}}}},
        {"additionalProperties", false}};
    protocol::ToolDefinition compile;
    compile.name = "compile";
    compile.description = "Compile the authored shader and return diagnostics";
    compile.input_schema = {{"type", "object"}, {"additionalProperties", false}};
    protocol::ToolDefinition capture;
    capture.name = "get_buffer_image";
    capture.description = "Capture the latest completed render target as a PNG image";
    capture.input_schema = {{"type", "object"}, {"properties", {
        {"buffer", {{"type", "string"}, {"enum", {"image", "bufferA", "bufferB", "bufferC", "bufferD"}}}},
        {"scale", {{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", 1}, {"default", 1.0}}}}},
        {"required", {"buffer"}}, {"additionalProperties", false}};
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
    if (!appImageHandler)
    {
        appImageHandler = [&dispatcher](const server::ToolContext& context, const std::function<bool()>& disabled)
            -> core::Result<protocol::ToolResult>
        {
            const auto token = context.cancellation;
            return imageResult(dispatcher.submit(Command(Command::Type::GetAppImage), std::chrono::seconds(5),
                [token, disabled] { return token.cancelled() || disabled(); }));
        };
    }
    appImagePolicy.setEnabled(appImageEnabled);
    auto builder = server::ServerBuilder();
    builder
        .name("Fragmentoy")
        .version("1.0")
        .with_transport(std::move(http))
        .add_tool(std::move(smoke), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            if (!context.arguments.is_object() || !context.arguments.empty())
                return protocol::ToolResult::error_text("fragmentoy_status takes no arguments");
            auto result = dispatch(Command(Command::Type::Status), context);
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
            Command command = Command(Command::Type::Open);
            command.path = args["path"].get<std::string>();
            if (command.path.empty() || command.path.find('\0') != std::string::npos)
                return protocol::ToolResult::error_text("Project path must be a nonempty absolute UTF-8 path");
            command.discardUnsaved = args.value("discard_unsaved", false);
            return projectResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(reload), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || args.size() > 1 || (args.size() == 1 &&
                (!args.contains("discard_unsaved") || !args["discard_unsaved"].is_boolean())))
                return protocol::ToolResult::error_text("Expected optional discard_unsaved boolean");
            auto command = Command(Command::Type::Reload);
            command.discardUnsaved = args.value("discard_unsaved", false);
            return projectResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(save), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || args.size() > 1 || (args.size() == 1 &&
                (!args.contains("path") || !args["path"].is_string())))
                return protocol::ToolResult::error_text("Expected optional path string");
            auto command = Command(Command::Type::Save);
            if (args.contains("path"))
            {
                command.path = args["path"].get<std::string>();
                if (command.path.empty() || command.path.find('\0') != std::string::npos)
                    return protocol::ToolResult::error_text("Project path must be a nonempty absolute UTF-8 path");
            }
            return projectResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(getProject), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            if (!context.arguments.is_object() || !context.arguments.empty())
                return protocol::ToolResult::error_text("get_project takes no arguments");
            auto result = dispatch(Command(Command::Type::GetProject), context);
            if (!result.error.empty())
                return protocol::ToolResult::error_text(std::move(result.error));
            protocol::Json state = {{"project", protocol::Json::parse(result.value)},
                {"path", result.path}, {"dirty", result.dirty}};
            auto response = protocol::ToolResult::text(state.dump());
            response.structured_content = std::move(state);
            return response;
        })
        .add_tool(std::move(setShader), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || args.size() != 2 || !args.contains("pass") || !args["pass"].is_string() ||
                !args.contains("code") || !args["code"].is_string())
                return protocol::ToolResult::error_text("Expected pass and code strings");
            Command command = Command(Command::Type::SetShaderCode);
            command.pass = args["pass"].get<std::string>();
            command.code = args["code"].get<std::string>();
            return projectResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(controlPasses), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            auto command = Command(Command::Type::ControlPasses);
            std::string error;
            if (!parseControlPassesArguments(context.arguments, command, error))
                return protocol::ToolResult::error_text(std::move(error));
            auto result = dispatch(std::move(command), context);
            if (!result.error.empty())
                return protocol::ToolResult::error_text(std::move(result.error));
            protocol::Json state = {{"success", true}, {"passes", result.passes}};
            auto response = protocol::ToolResult::text(state.dump());
            response.structured_content = std::move(state);
            return response;
        })
        .add_tool(std::move(capture), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            auto command = Command(Command::Type::GetBufferImage);
            std::string error;
            if (!parseBufferImageArguments(context.arguments, command, error))
                return protocol::ToolResult::error_text(std::move(error));
            return imageResult(dispatch(std::move(command), context));
        })
        .add_tool(std::move(compile), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            if (!context.arguments.is_object() || !context.arguments.empty())
                return protocol::ToolResult::error_text("compile takes no arguments");
            auto result = dispatch(Command(Command::Type::Compile), context);
            if (!result.error.empty())
                return protocol::ToolResult::error_text(std::move(result.error));
            protocol::Json diagnostics = protocol::Json::array();
            for (const auto& item : result.diagnostics)
                diagnostics.push_back({{"source", item.source}, {"line", item.line},
                    {"column", item.column}, {"message", item.message}});
            protocol::Json state = {{"success", result.success}, {"raw_diagnostic", result.value},
                {"diagnostics", std::move(diagnostics)}};
            auto response = protocol::ToolResult::text(state.dump());
            response.structured_content = std::move(state);
            return response;
        });
    {
        protocol::ToolDefinition appImage;
        appImage.name = "get_app_image";
        appImage.description = "Capture the composited application framebuffer as a PNG image";
        appImage.input_schema = {{"type", "object"}, {"additionalProperties", false}};
        builder.add_tool(std::move(appImage), [this, handler = std::move(appImageHandler)]
            (const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto accepted = appImagePolicy.snapshot();
            if (!appImagePolicy.accepts(accepted))
                return protocol::ToolResult::error_text("get_app_image is disabled");
            if (!context.arguments.is_object() || !context.arguments.empty())
                return protocol::ToolResult::error_text("get_app_image takes no arguments");
            return handler(context, [this, accepted] { return !appImagePolicy.accepts(accepted); });
        });
    }
    protocol::ServerCapabilities capabilities;
    capabilities.tools.enabled = true;
    builder.with_capabilities(std::move(capabilities));
    auto result = builder.build();
    if (!result)
        throw std::runtime_error("Cannot initialize MCP server: " + result.error().message);
    server = std::move(*result);
    server->set_tools_list_handler([this](const protocol::PaginatedRequestParams&, const server::SessionContext&)
        -> core::Result<protocol::ToolsListResult>
    {
        protocol::ToolsListResult result;
        result.tools = server->list_tools();
        if (!appImagePolicy.enabled())
            std::erase_if(result.tools, [](const auto& tool) { return tool.name == "get_app_image"; });
        return result;
    });
    worker = std::thread([this]
    {
        const auto started = server->start();
        if (!started)
        {
            startupFailed.store(true, std::memory_order_relaxed);
            std::cerr << "MCP server failed: " << started.error().message << '\n';
        }
    });
}

bool Service::hasStartupFailed() const
{
    return startupFailed.load(std::memory_order_relaxed);
}

void Service::setAppImageEnabled(const bool enabled)
{
    appImagePolicy.setEnabled(enabled);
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
