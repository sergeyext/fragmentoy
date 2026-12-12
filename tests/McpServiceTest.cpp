#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <httplib.h>
#include <stb_image.h>

#include "Mcp/BufferImage.hpp"
#include "Mcp/Service.hpp"
#include "Mcp/OptionalTool.hpp"
#include "Mcp/Dispatcher.hpp"


TEST(McpServiceTest, RequiresNonemptyToken)
{
    Ftoy::Mcp::Dispatcher dispatcher;
    EXPECT_THROW(Ftoy::Mcp::Service(8765, "", dispatcher), std::invalid_argument);
}

TEST(McpServiceTest, ImmediateShutdownDoesNotHang)
{
    for (int i = 0; i < 20; ++i)
    {
        Ftoy::Mcp::Dispatcher dispatcher;
        Ftoy::Mcp::Service service(18767, "test-token", dispatcher);
    }
}

TEST(McpServiceTest, ReportsFailureWhenPortIsOccupied)
{
    httplib::Server occupied;
    occupied.set_socket_options([](socket_t) {});
    const auto port = occupied.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { occupied.listen_after_bind(); });
    occupied.wait_until_ready();
    {
        Ftoy::Mcp::Dispatcher dispatcher;
        Ftoy::Mcp::Service service(port, "test-token", dispatcher);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!service.hasStartupFailed() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        EXPECT_TRUE(service.hasStartupFailed());
    }
    occupied.stop();
    listener.join();
}


TEST(McpServiceTest, ValidatesCaptureArguments)
{
    auto command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::GetBufferImage);
    std::string error;
    EXPECT_TRUE(Ftoy::Mcp::parseBufferImageArguments({{"buffer", "bufferD"}}, command, error));
    EXPECT_EQ(command.target, Ftoy::Render::CaptureTarget::BufferD);
    EXPECT_EQ(command.scale, 1.0);
    EXPECT_FALSE(Ftoy::Mcp::parseBufferImageArguments({{"buffer", "cubeA"}}, command, error));
    EXPECT_NE(error.find("Cube A"), std::string::npos);
    EXPECT_FALSE(Ftoy::Mcp::parseBufferImageArguments({{"buffer", "volumeA"}}, command, error));
    EXPECT_NE(error.find("Volume A"), std::string::npos);
    EXPECT_FALSE(Ftoy::Mcp::parseBufferImageArguments({{"buffer", "sound"}}, command, error));
    for (const auto& arguments : std::vector<mcp::protocol::Json> {
             mcp::protocol::Json::object(), {{"buffer", "unknown"}}, {{"buffer", "image"}, {"extra", 1}},
             {{"buffer", "image"}, {"scale", 0}}, {{"buffer", "image"}, {"scale", -1}},
             {{"buffer", "image"}, {"scale", 1.1}}, {{"buffer", "image"}, {"scale", nullptr}},
             {{"buffer", "image"}, {"scale", true}}, {{"buffer", "image"}, {"scale", "0.5"}},
             {{"buffer", "image"}, {"scale", std::numeric_limits<double>::infinity()}}})
    {
        command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::GetBufferImage);
        EXPECT_FALSE(Ftoy::Mcp::parseBufferImageArguments(arguments, command, error)) << arguments;
    }
    EXPECT_TRUE(Ftoy::Mcp::parseBufferImageArguments({{"buffer", "image"}, {"scale", 0.25}}, command, error));
    EXPECT_DOUBLE_EQ(command.scale, 0.25);
}

TEST(McpServiceTest, EncodesAsymmetricRgbaAsPng)
{
    const Ftoy::Render::CapturedImage image {2, 2, {255, 0, 0, 255, 0, 255, 0, 255,
                                             0, 0, 255, 255, 255, 255, 255, 255}};
    std::string encoded, error;
    ASSERT_TRUE(Ftoy::Mcp::encodeBufferImage(image, encoded, error)) << error;
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<unsigned char> bytes;
    unsigned accumulator = 0;
    int bits = 0;
    for (const auto c : encoded)
    {
        if (c == '=') break;
        const auto pos = alphabet.find(c);
        ASSERT_NE(pos, std::string_view::npos);
        accumulator = (accumulator << 6) | static_cast<unsigned>(pos);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            bytes.push_back(static_cast<unsigned char>(accumulator >> bits));
        }
    }
    int width = 0, height = 0, components = 0;
    auto* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &components, 4);
    ASSERT_NE(pixels, nullptr);
    EXPECT_EQ(width, 2);
    EXPECT_EQ(height, 2);
    EXPECT_TRUE(std::equal(image.pixels.begin(), image.pixels.end(), pixels));
    stbi_image_free(pixels);
    EXPECT_FALSE(Ftoy::Mcp::encodeBufferImage({2, 2, {}}, encoded, error));
}

TEST(McpServiceTest, OptionalAvailabilityInvalidatesQueuedRequestsAcrossTransitions)
{
    Ftoy::Mcp::OptionalTool policy;
    EXPECT_FALSE(policy.enabled());
    EXPECT_FALSE(policy.accepts(policy.snapshot()));
    EXPECT_TRUE(policy.setEnabled(true));
    EXPECT_FALSE(policy.setEnabled(true));
    const auto accepted = policy.snapshot();
    EXPECT_TRUE(policy.enabled());
    EXPECT_TRUE(policy.accepts(accepted));
    EXPECT_TRUE(policy.setEnabled(false));
    EXPECT_FALSE(policy.accepts(accepted));
    EXPECT_TRUE(policy.setEnabled(true));
    EXPECT_FALSE(policy.accepts(accepted));
    EXPECT_TRUE(policy.accepts(policy.snapshot()));
}

TEST(McpServiceTest, DynamicDiscoveryAndDisabledCalls)
{
    httplib::Server temporaryServer;
    const auto port = temporaryServer.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { temporaryServer.listen_after_bind(); });
    temporaryServer.wait_until_ready();
    temporaryServer.stop();
    listener.join();
    Ftoy::Mcp::Dispatcher dispatcher;
    Ftoy::Mcp::Service service(port, "test-token", dispatcher,
        [](const mcp::server::ToolContext&, const std::function<bool()>& cancelled)
            -> mcp::core::Result<mcp::protocol::ToolResult>
        {
            return cancelled() ? mcp::protocol::ToolResult::error_text("disabled") :
                mcp::protocol::ToolResult::text("stub");
        });
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(1, 0);
    client.set_read_timeout(3, 0);
    const httplib::Headers base {{"Authorization", "Bearer test-token"},
        {"Accept", "application/json, text/event-stream"}};
    auto initialize = [&]() -> std::string
    {
        const std::string body = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{)"
            R"("protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})";
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            const auto response = client.Post("/mcp", base, body, "application/json");
            if (response && response->status == 200)
            {
                const auto body = mcp::protocol::Json::parse(response->body);
                EXPECT_FALSE(body["result"]["capabilities"]["tools"].value("listChanged", false));
                return response->get_header_value("Mcp-Session-Id");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return {};
    };
    const auto first = initialize();
    ASSERT_FALSE(first.empty());
    auto headers = [&](const std::string& session)
    {
        auto result = base;
        result.emplace("Mcp-Session-Id", session);
        result.emplace("MCP-Protocol-Version", "2025-03-26");
        return result;
    };
    const auto initialized = client.Post("/mcp", headers(first),
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "application/json");
    ASSERT_TRUE(initialized);
    ASSERT_EQ(initialized->status, 202);
    auto call = [&](const std::string& body)
    {
        return client.Post("/mcp", headers(first), body, "application/json");
    };
    const std::string list = R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})";
    const std::string invoke = R"({"jsonrpc":"2.0","id":3,"method":"tools/call",)"
        R"("params":{"name":"get_app_image","arguments":{}}})";
    auto response = call(list);
    ASSERT_TRUE(response);
    EXPECT_EQ(response->body.find("get_app_image"), std::string::npos);
    EXPECT_NE(response->body.find("fragmentoy_status"), std::string::npos);
    response = call(invoke);
    ASSERT_TRUE(response);
    EXPECT_NE(response->body.find("disabled"), std::string::npos);
    service.setAppImageEnabled(true);
    response = call(list);
    ASSERT_TRUE(response);
    const auto tools = mcp::protocol::Json::parse(response->body)["result"]["tools"];
    const auto control = std::find_if(tools.begin(), tools.end(), [](const auto& tool)
        { return tool["name"] == "control_passes"; });
    ASSERT_NE(control, tools.end());
    EXPECT_EQ((*control)["inputSchema"]["properties"]["action"]["default"], "list");
    EXPECT_EQ((*control)["inputSchema"]["additionalProperties"], false);
    EXPECT_EQ(std::count_if(tools.begin(), tools.end(), [](const auto& tool)
        { return tool["name"] == "control_passes"; }), 1);
    const auto channel = std::find_if(tools.begin(), tools.end(), [](const auto& tool)
        { return tool["name"] == "control_channel"; });
    ASSERT_NE(channel, tools.end());
    EXPECT_EQ((*channel)["inputSchema"]["properties"]["action"]["default"], "get");
    EXPECT_EQ((*channel)["inputSchema"]["required"], (mcp::protocol::Json::array({"pass", "channel"})));
    EXPECT_EQ((*channel)["inputSchema"]["additionalProperties"], false);
    const auto& mediaTypes = (*channel)["inputSchema"]["properties"]["source"]["oneOf"][2]
        ["properties"]["type"]["enum"];
    EXPECT_NE(std::find(mediaTypes.begin(), mediaTypes.end(), "video"), mediaTypes.end());
    Ftoy::Project::ProjectChannel current;
    const auto callChannel = [&](const mcp::protocol::Json& arguments)
    {
        const mcp::protocol::Json request = {{"jsonrpc", "2.0"}, {"id", 21}, {"method", "tools/call"},
            {"params", {{"name", "control_channel"}, {"arguments", arguments}}}};
        auto response = std::async(std::launch::async, [&]
        {
            httplib::Client caller("127.0.0.1", port);
            caller.set_read_timeout(3, 0);
            return caller.Post("/mcp", headers(first), request.dump(), "application/json");
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (dispatcher.pending() == 0 && response.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready &&
               std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        dispatcher.drain([&](Ftoy::Mcp::Command command)
        {
            if (command.channelAction == Ftoy::Mcp::Command::ChannelAction::Set)
            {
                const auto& source = *command.channelPatch.source;
                current.source = source.type;
                current.assetId = source.assetId;
                current.assetPath = source.assetPath;
                current.sampler.filter = *command.channelPatch.filter;
                current.sampler.repeat = *command.channelPatch.repeat;
                current.sampler.anisotropy = *command.channelPatch.anisotropy;
            }
            else if (command.channelAction == Ftoy::Mcp::Command::ChannelAction::Remove)
                current.source = Ftoy::Project::ChannelSource::None;
            Ftoy::Mcp::DispatchResult result;
            result.channel = current;
            if (current.source == Ftoy::Project::ChannelSource::Video)
                result.samplerApplicability = {true, true, true};
            return result;
        });
        const auto reply = response.get();
        EXPECT_TRUE(reply);
        return reply ? mcp::protocol::Json::parse(reply->body)["result"]["structuredContent"] : mcp::protocol::Json {};
    };
    for (const auto& identity : {mcp::protocol::Json {{"id", "video-stem"}},
                                 mcp::protocol::Json {{"path", "media/video.webm"}}})
    {
        const auto set = callChannel({{"pass", "image"}, {"channel", 0}, {"action", "set"},
            {"source", {{"type", "video"}, {"asset", identity}}},
            {"sampler", {{"repeat", false}, {"filter", "mipmap"}, {"anisotropy", 8}}}});
        EXPECT_EQ(set["source"]["type"], "video");
        EXPECT_EQ(set["source"]["asset"], identity);
        EXPECT_EQ(set["sampler"], (mcp::protocol::Json {{"repeat", false}, {"filter", "mipmap"}, {"anisotropy", 8}}));
        const auto get = callChannel({{"pass", "image"}, {"channel", 0}, {"action", "get"}});
        EXPECT_EQ(get["source"], set["source"]);
        const auto remove = callChannel({{"pass", "image"}, {"channel", 0}, {"action", "remove"}});
        EXPECT_EQ(remove["source"]["type"], "none");
    }
    EXPECT_EQ(std::count_if(tools.begin(), tools.end(), [](const auto& tool)
        { return tool["name"] == "get_app_image"; }), 1);
    EXPECT_NE(response->body.find("fragmentoy_status"), std::string::npos);
    response = call(invoke);
    ASSERT_TRUE(response);
    EXPECT_NE(response->body.find("stub"), std::string::npos);

    service.setAppImageEnabled(false);
    service.setAppImageEnabled(true);
    service.setAppImageEnabled(true);
    service.setAppImageEnabled(false);
    response = call(list);
    ASSERT_TRUE(response);
    EXPECT_EQ(response->body.find("get_app_image"), std::string::npos);
    response = call(invoke);
    ASSERT_TRUE(response);
    EXPECT_NE(response->body.find("disabled"), std::string::npos);
}

TEST(McpServiceTest, DisableRejectsQueuedRequestBeforeExecution)
{
    Ftoy::Mcp::OptionalTool policy;
    policy.setEnabled(true);
    const auto accepted = policy.snapshot();
    Ftoy::Mcp::Dispatcher dispatcher;
    Ftoy::Mcp::DispatchResult result;
    std::thread caller([&]
    {
        result = dispatcher.submit(Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::Status), std::chrono::seconds(2),
            [&] { return !policy.accepts(accepted); });
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (dispatcher.pending() == 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    const auto queued = dispatcher.pending() == 1;
    policy.setEnabled(false);
    policy.setEnabled(true);
    bool executed = false;
    dispatcher.drain([&](Ftoy::Mcp::Command)
    {
        executed = true;
        return Ftoy::Mcp::DispatchResult{};
    });
    caller.join();
    EXPECT_TRUE(queued);
    EXPECT_FALSE(executed);
    EXPECT_FALSE(result.error.empty());
}

TEST(McpServiceTest, EncodesAnImageLargerThanTheFormer64MiBLimit)
{
    Ftoy::Render::CapturedImage image;
    image.width = 4096;
    image.height = 4097;
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height * 4, 255);
    std::string encoded, error;
    EXPECT_TRUE(Ftoy::Mcp::encodeBufferImage(image, encoded, error)) << error;
    EXPECT_FALSE(encoded.empty());
}

TEST(McpServiceTest, ValidatesControlPassesArguments)
{
    auto command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::ControlPasses);
    std::string error;
    EXPECT_TRUE(Ftoy::Mcp::parseControlPassesArguments(mcp::protocol::Json::object(), command, error));
    EXPECT_EQ(command.passAction, Ftoy::Mcp::Command::PassAction::List);
    EXPECT_TRUE(Ftoy::Mcp::parseControlPassesArguments({{"action", "add"}, {"pass", "cubeA"}}, command, error));
    EXPECT_EQ(command.passAction, Ftoy::Mcp::Command::PassAction::Add);
    EXPECT_EQ(command.pass, "cubeA");
    EXPECT_TRUE(Ftoy::Mcp::parseControlPassesArguments({{"action", "add"}, {"pass", "sound"}}, command, error));
    EXPECT_EQ(command.pass, "sound");
    for (const auto& args : std::vector<mcp::protocol::Json> {
             nullptr, {{"action", nullptr}}, {{"action", "List"}}, {{"action", "list"}, {"pass", "image"}},
             {{"pass", "image"}}, {{"action", "add"}}, {{"action", "remove"}, {"pass", nullptr}},
             {{"action", "remove"}, {"pass", "CubeA"}}, {{"extra", 1}},
             {{"action", "add"}, {"pass", "common"}, {"extra", 1}} })
        EXPECT_FALSE(Ftoy::Mcp::parseControlPassesArguments(args, command, error)) << args;
}

TEST(McpServiceTest, ValidatesControlChannelArguments)
{
    auto command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::ControlChannel);
    std::string error;
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0}}, command, error));
    EXPECT_EQ(command.channelAction, Ftoy::Mcp::Command::ChannelAction::Get);
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "cubeA"}, {"channel", 3}, {"action", "set"},
        {"source", {{"type", "buffer"}, {"buffer", "A"}}},
        {"sampler", {{"repeat", false}, {"filter", "nearest"}, {"anisotropy", 16}}}}, command, error));
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "sound"}, {"channel", 3}, {"action", "set"},
        {"source", {{"type", "keyboard"}}}}, command, error));
    EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0}, {"action", "set"},
        {"source", {{"type", "sound"}}}}, command, error));
    for (const auto& args : std::vector<mcp::protocol::Json> {
        nullptr, {{"pass", "common"}, {"channel", 0}}, {{"pass", "image"}, {"channel", true}},
        {{"pass", "image"}, {"channel", 1.5}}, {{"pass", "image"}, {"channel", 4}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}, {"sampler", mcp::protocol::Json::object()}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}, {"sampler", {{"flipY", false}}}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}, {"sampler", {{"anisotropy", true}}}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}, {"source", {{"type", "buffer"}, {"buffer", "a"}}}},
        {{"pass", "image"}, {"channel", 0}, {"source", {{"type", "none"}}}},
        {{"pass", "image"}, {"channel", 0}, {"action", "set"}, {"source", {{"type", "texture2d"},
            {"asset", {{"id", "a"}, {"path", "b"}}}}}} })
        EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments(args, command, error)) << args;
}

TEST(McpServiceTest, GeneratedVolumeChannelArguments)
{
    auto command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::ControlChannel);
    auto error = std::string {};
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "volumeA"}, {"channel", 0},
        {"action", "set"}, {"source", {{"type", "volumeA"}}},
        {"sampler", {{"filter", "mipmap"}, {"repeat", false}, {"anisotropy", 16}}}}, command, error));
    ASSERT_TRUE(command.channelPatch.source);
    EXPECT_EQ(command.channelPatch.source->type, Ftoy::Project::ChannelSource::VolumeA);
    EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
        {"action", "set"}, {"source", {{"type", "volumeA"}, {"buffer", "A"}}}}, command, error));
    EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
        {"action", "set"}, {"source", {{"type", "volumeA"}, {"asset", {{"id", "x"}}}}}}, command, error));
    EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
        {"action", "set"}, {"sampler", {{"flipY", true}}}}, command, error));
}

TEST(McpServiceTest, VideoChannelArguments)
{
    auto command = Ftoy::Mcp::Command(Ftoy::Mcp::Command::Type::ControlChannel);
    auto error = std::string {};
    for (const auto& key : {"id", "path"})
    {
        const mcp::protocol::Json source = {{"type", "video"}, {"asset", {{key, "movie.webm"}}}};
        ASSERT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
            {"action", "set"}, {"source", source},
            {"sampler", {{"repeat", false}, {"filter", "mipmap"}, {"anisotropy", 8}}}}, command, error)) << error;
        ASSERT_TRUE(command.channelPatch.source);
        EXPECT_EQ(command.channelPatch.source->type, Ftoy::Project::ChannelSource::Video);
        EXPECT_EQ(key == std::string_view("id") ? command.channelPatch.source->assetId :
            command.channelPatch.source->assetPath, "movie.webm");
        EXPECT_EQ(command.channelPatch.filter, Ftoy::Project::ProjectSampler::Filter::Mipmap);
        EXPECT_EQ(command.channelPatch.repeat, false);
        EXPECT_EQ(command.channelPatch.anisotropy, 8);
    }
    for (const auto& asset : std::vector<mcp::protocol::Json> {
        mcp::protocol::Json::object(), {{"id", ""}}, {{"id", "a"}, {"path", "b"}}, {{"path", 3}}})
        EXPECT_FALSE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
            {"action", "set"}, {"source", {{"type", "video"}, {"asset", asset}}}}, command, error));
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
        {"action", "get"}}, command, error));
    EXPECT_TRUE(Ftoy::Mcp::parseControlChannelArguments({{"pass", "image"}, {"channel", 0},
        {"action", "remove"}}, command, error));
}
