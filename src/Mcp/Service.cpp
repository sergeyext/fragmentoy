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


namespace Ftoy::Mcp
{

using namespace mcp;

static bool onlyKeys(const protocol::Json& object, const std::initializer_list<std::string_view> keys)
{
    if (!object.is_object()) return false;
    for (auto it = object.begin(); it != object.end(); ++it)
        if (std::ranges::find(keys, it.key()) == keys.end()) return false;
    return true;
}

bool parseControlChannelArguments(const protocol::Json& args, Command& command, std::string& error)
{
    const auto invalid = [&error](const char* message) { error = message; return false; };
    if (!onlyKeys(args, {"pass", "channel", "action", "source", "sampler"}) ||
        !args.contains("pass") || !args["pass"].is_string() || !args.contains("channel") ||
        !args["channel"].is_number_integer() || args["channel"] < 0 || args["channel"] > 3 ||
        (args.contains("action") && !args["action"].is_string()))
        return invalid("Expected render pass, channel integer 0 through 3 and optional action");
    command.pass = args["pass"].get<std::string>();
    constexpr std::array<std::string_view, 8> names {
        "image", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "volumeA", "sound"};
    if (std::ranges::find(names, command.pass) == names.end()) return invalid("Unknown render pass");
    command.channel = args["channel"].get<int>();
    const auto action = args.value("action", std::string("get"));
    if (action == "get") command.channelAction = Command::ChannelAction::Get;
    else if (action == "set") command.channelAction = Command::ChannelAction::Set;
    else if (action == "remove") command.channelAction = Command::ChannelAction::Remove;
    else return invalid("Action must be get, set or remove");
    command.channelPatch = {};
    if (command.channelAction != Command::ChannelAction::Set)
    {
        if (args.contains("source") || args.contains("sampler"))
            return invalid("Source and sampler are allowed only for set");
        return true;
    }
    if (args.contains("source"))
    {
        const auto& source = args["source"];
        if (!onlyKeys(source, {"type", "buffer", "asset"}) || !source.contains("type") || !source["type"].is_string())
            return invalid("Expected a channel source object with type");
        const auto type = source["type"].get<std::string>();
        App::ChannelSourceValue value;
        if (type == "none") value.type = Project::ChannelSource::None;
        else if (type == "keyboard") value.type = Project::ChannelSource::Keyboard;
        else if (type == "cubeA") value.type = Project::ChannelSource::CubeA;
        else if (type == "volumeA") value.type = Project::ChannelSource::VolumeA;
        else if (type == "buffer") value.type = Project::ChannelSource::Buffer;
        else if (type == "texture2d") value.type = Project::ChannelSource::Texture2D;
        else if (type == "cubemap") value.type = Project::ChannelSource::Cubemap;
        else if (type == "volume") value.type = Project::ChannelSource::Volume;
        else if (type == "video") value.type = Project::ChannelSource::Video;
        else return invalid("Unknown channel source type");
        const bool asset = value.type == Project::ChannelSource::Texture2D ||
            value.type == Project::ChannelSource::Cubemap || value.type == Project::ChannelSource::Volume ||
            value.type == Project::ChannelSource::Video;
        if (value.type == Project::ChannelSource::Buffer)
        {
            if (source.size() != 2 || !source.contains("buffer") || !source["buffer"].is_string())
                return invalid("Buffer source requires buffer A through D");
            const auto name = source["buffer"].get<std::string>();
            if (name.size() != 1 || name[0] < 'A' || name[0] > 'D')
                return invalid("Buffer source requires buffer A through D");
            value.buffer = name[0] - 'A';
        }
        else if (asset)
        {
            if (source.size() != 2 || !source.contains("asset") || !onlyKeys(source["asset"], {"id", "path"}) ||
                source["asset"].size() != 1)
                return invalid("Asset source requires exactly one id or relative path");
            const auto& identity = source["asset"];
            const auto key = identity.contains("id") ? "id" : "path";
            if (!identity.contains(key) || !identity[key].is_string())
                return invalid("Asset identity must be a string");
            const auto text = identity[key].get<std::string>();
            if (text.empty() || text.find('\0') != std::string::npos) return invalid("Asset identity must be nonempty");
            if (identity.contains("id")) value.assetId = text;
            else value.assetPath = text;
        }
        else if (source.size() != 1) return invalid("Unexpected channel source field");
        command.channelPatch.source = std::move(value);
    }
    if (args.contains("sampler"))
    {
        const auto& sampler = args["sampler"];
        if (!onlyKeys(sampler, {"repeat", "filter", "anisotropy"})) return invalid("Unknown sampler field");
        if (sampler.contains("repeat"))
        {
            if (!sampler["repeat"].is_boolean()) return invalid("repeat must be boolean");
            command.channelPatch.repeat = sampler["repeat"].get<bool>();
        }
        if (sampler.contains("filter"))
        {
            if (!sampler["filter"].is_string()) return invalid("filter must be nearest, linear or mipmap");
            const auto filter = sampler["filter"].get<std::string>();
            if (filter == "nearest") command.channelPatch.filter = Project::ProjectSampler::Filter::Nearest;
            else if (filter == "linear") command.channelPatch.filter = Project::ProjectSampler::Filter::Linear;
            else if (filter == "mipmap") command.channelPatch.filter = Project::ProjectSampler::Filter::Mipmap;
            else return invalid("filter must be nearest, linear or mipmap");
        }
        if (sampler.contains("anisotropy"))
        {
            const auto& value = sampler["anisotropy"];
            if (!value.is_number_integer() || value < 1 || value > 16)
                return invalid("anisotropy must be integer 1 through 16");
            command.channelPatch.anisotropy = value.get<int>();
        }
    }
    if (!command.channelPatch.source && !command.channelPatch.repeat && !command.channelPatch.filter &&
        !command.channelPatch.anisotropy) return invalid("Set requires a source or nonempty sampler");
    return true;
}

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
        if (!Project::sourceIdForName(command.pass))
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
        {"enum", {"image", "bufferA", "bufferB", "bufferC", "bufferD", "common", "cubeA", "volumeA", "sound"}}}},
        {"code", {{"type", "string"}}}}}, {"required", {"pass", "code"}}, {"additionalProperties", false}};
    protocol::ToolDefinition controlPasses;
    controlPasses.name = "control_passes";
    controlPasses.description = "List, add or remove project passes";
    controlPasses.input_schema = {{"type", "object"}, {"properties", {
        {"action", {{"type", "string"}, {"enum", {"list", "add", "remove"}}, {"default", "list"}}},
        {"pass", {{"type", "string"},
            {"enum", {"image", "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "volumeA", "sound"}}}}}},
        {"additionalProperties", false}};
    protocol::ToolDefinition controlChannel;
    controlChannel.name = "control_channel";
    controlChannel.description = "Read or update a channel source and sampler";
    const protocol::Json assetSchema = {{"type", "object"}, {"properties", {
        {"id", {{"type", "string"}, {"minLength", 1}}}, {"path", {{"type", "string"}, {"minLength", 1}}}}},
        {"oneOf", {{{"required", {"id"}}}, {{"required", {"path"}}}}}, {"additionalProperties", false}};
    const protocol::Json sourceSchema = {{"oneOf", {
        {{"type", "object"}, {"properties", {{"type", {{"type", "string"},
            {"enum", {"none", "keyboard", "cubeA", "volumeA"}}}}}}, {"required", {"type"}}, {"additionalProperties", false}},
        {{"type", "object"}, {"properties", {{"type", {{"const", "buffer"}}},
            {"buffer", {{"type", "string"}, {"enum", {"A", "B", "C", "D"}}}}}},
            {"required", {"type", "buffer"}}, {"additionalProperties", false}},
        {{"type", "object"}, {"properties", {{"type", {{"type", "string"},
            {"enum", {"texture2d", "cubemap", "volume", "video"}}}}, {"asset", assetSchema}}},
            {"required", {"type", "asset"}}, {"additionalProperties", false}}
    }}};
    const protocol::Json samplerSchema = {{"type", "object"}, {"properties", {
        {"repeat", {{"type", "boolean"}}},
        {"filter", {{"type", "string"}, {"enum", {"nearest", "linear", "mipmap"}}}},
        {"anisotropy", {{"type", "integer"}, {"minimum", 1}, {"maximum", 16}}}}},
        {"additionalProperties", false}};
    controlChannel.input_schema = {{"type", "object"}, {"properties", {
        {"pass", {{"type", "string"},
            {"enum", {"image", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "volumeA", "sound"}}}},
        {"channel", {{"type", "integer"}, {"minimum", 0}, {"maximum", 3}}},
        {"action", {{"type", "string"}, {"enum", {"get", "set", "remove"}}, {"default", "get"}}},
        {"source", sourceSchema}, {"sampler", samplerSchema}}},
        {"required", {"pass", "channel"}}, {"additionalProperties", false}};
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
    const auto dispatch = [&dispatcher](const Command& command, const server::ToolContext& context)
    {
        auto tok = context.cancellation;
        return dispatcher.submit(command, std::chrono::seconds(5),
            [tok] { return tok.cancelled(); });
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
            return projectResult(dispatch(command, context));
        })
        .add_tool(std::move(reload), [dispatch, projectResult](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            const auto& args = context.arguments;
            if (!args.is_object() || args.size() > 1 || (args.size() == 1 &&
                (!args.contains("discard_unsaved") || !args["discard_unsaved"].is_boolean())))
                return protocol::ToolResult::error_text("Expected optional discard_unsaved boolean");
            auto command = Command(Command::Type::Reload);
            command.discardUnsaved = args.value("discard_unsaved", false);
            return projectResult(dispatch(command, context));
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
            return projectResult(dispatch(command, context));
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
            return projectResult(dispatch(command, context));
        })
        .add_tool(std::move(controlPasses), [dispatch](const server::ToolContext& context) -> core::Result<protocol::ToolResult>
        {
            auto command = Command(Command::Type::ControlPasses);
            std::string error;
            if (!parseControlPassesArguments(context.arguments, command, error))
                return protocol::ToolResult::error_text(std::move(error));
            auto result = dispatch(command, context);
            if (!result.error.empty())
                return protocol::ToolResult::error_text(std::move(result.error));
            protocol::Json state = {{"success", true}, {"passes", result.passes}};
            auto response = protocol::ToolResult::text(state.dump());
            response.structured_content = std::move(state);
            return response;
        })
        .add_tool(std::move(controlChannel), [dispatch](const server::ToolContext& context)
            -> core::Result<protocol::ToolResult>
        {
            auto command = Command(Command::Type::ControlChannel);
            std::string error;
            if (!parseControlChannelArguments(context.arguments, command, error))
                return protocol::ToolResult::error_text(std::move(error));
            auto result = dispatch(command, context);
            if (!result.error.empty()) return protocol::ToolResult::error_text(std::move(result.error));
            const auto& channel = result.channel;
            protocol::Json source;
            switch (channel.source)
            {
            case Project::ChannelSource::None: source = {{"type", "none"}}; break;
            case Project::ChannelSource::Keyboard: source = {{"type", "keyboard"}}; break;
            case Project::ChannelSource::CubeA: source = {{"type", "cubeA"}}; break;
            case Project::ChannelSource::VolumeA: source = {{"type", "volumeA"}}; break;
            case Project::ChannelSource::Buffer:
                source = {{"type", "buffer"}, {"buffer", std::string(1, static_cast<char>('A' + channel.buffer))}};
                break;
            case Project::ChannelSource::Texture2D:
            case Project::ChannelSource::Cubemap:
            case Project::ChannelSource::Volume:
            case Project::ChannelSource::Video:
                source = {{"type", channel.source == Project::ChannelSource::Texture2D ? "texture2d" :
                    channel.source == Project::ChannelSource::Cubemap ? "cubemap" :
                    channel.source == Project::ChannelSource::Volume ? "volume" : "video"},
                    {"asset", channel.assetId.empty() ? protocol::Json{{"path", channel.assetPath}} :
                        protocol::Json{{"id", channel.assetId}}}};
                break;
            }
            auto sampler = protocol::Json::object();
            if (result.samplerApplicability.repeat) sampler["repeat"] = channel.sampler.repeat;
            if (result.samplerApplicability.filter)
                sampler["filter"] = channel.sampler.filter == Project::ProjectSampler::Filter::Nearest ? "nearest" :
                    channel.sampler.filter == Project::ProjectSampler::Filter::Linear ? "linear" : "mipmap";
            if (result.samplerApplicability.anisotropy) sampler["anisotropy"] = channel.sampler.anisotropy;
            protocol::Json state = {{"success", true}, {"pass", command.pass}, {"channel", command.channel},
                {"source", std::move(source)}, {"sampler", std::move(sampler)}};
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
            return imageResult(dispatch(command, context));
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
} // namespace Ftoy::Mcp
