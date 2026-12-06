#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <httplib.h>
#include <stb_image.h>

#include "mcp/BufferImage.hpp"
#include "mcp/Service.hpp"
#include "mcp/OptionalTool.hpp"
#include "mcp/Dispatcher.hpp"


TEST(McpServiceTest, RequiresNonemptyToken)
{
    mcp::Dispatcher dispatcher;
    EXPECT_THROW(mcp::Service(8765, "", dispatcher), std::invalid_argument);
}

TEST(McpServiceTest, ImmediateShutdownDoesNotHang)
{
    for (int i = 0; i < 20; ++i)
    {
        mcp::Dispatcher dispatcher;
        mcp::Service service(18767, "test-token", dispatcher);
    }
}


TEST(McpServiceTest, ValidatesCaptureArguments)
{
    auto command = mcp::Command(mcp::Command::Type::GetBufferImage);
    std::string error;
    EXPECT_TRUE(mcp::parseBufferImageArguments({{"buffer", "bufferD"}}, command, error));
    EXPECT_EQ(command.target, render::CaptureTarget::BufferD);
    EXPECT_EQ(command.scale, 1.0);
    for (const auto& arguments : std::vector<mcp::protocol::Json> {
             mcp::protocol::Json::object(), {{"buffer", "unknown"}}, {{"buffer", "image"}, {"extra", 1}},
             {{"buffer", "image"}, {"scale", 0}}, {{"buffer", "image"}, {"scale", -1}},
             {{"buffer", "image"}, {"scale", 1.1}}, {{"buffer", "image"}, {"scale", nullptr}},
             {{"buffer", "image"}, {"scale", true}}, {{"buffer", "image"}, {"scale", "0.5"}},
             {{"buffer", "image"}, {"scale", std::numeric_limits<double>::infinity()}}})
    {
        command = mcp::Command(mcp::Command::Type::GetBufferImage);
        EXPECT_FALSE(mcp::parseBufferImageArguments(arguments, command, error)) << arguments;
    }
    EXPECT_TRUE(mcp::parseBufferImageArguments({{"buffer", "image"}, {"scale", 0.25}}, command, error));
    EXPECT_DOUBLE_EQ(command.scale, 0.25);
}

TEST(McpServiceTest, EncodesAsymmetricRgbaAsPng)
{
    const render::CapturedImage image {2, 2, {255, 0, 0, 255, 0, 255, 0, 255,
                                             0, 0, 255, 255, 255, 255, 255, 255}};
    std::string encoded, error;
    ASSERT_TRUE(mcp::encodeBufferImage(image, encoded, error)) << error;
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
    EXPECT_FALSE(mcp::encodeBufferImage({2, 2, {}}, encoded, error));
}

TEST(McpServiceTest, OptionalAvailabilityInvalidatesQueuedRequestsAcrossTransitions)
{
    mcp::OptionalTool policy;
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

TEST(McpServiceTest, DynamicDiscoveryAndNotificationsReachBothSessions)
{
    httplib::Server temporaryServer;
    const auto port = temporaryServer.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { temporaryServer.listen_after_bind(); });
    temporaryServer.wait_until_ready();
    temporaryServer.stop();
    listener.join();
    mcp::Dispatcher dispatcher;
    mcp::Service service(port, "test-token", dispatcher,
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
                EXPECT_TRUE(body["result"]["capabilities"]["tools"]["listChanged"].get<bool>());
                return response->get_header_value("Mcp-Session-Id");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return {};
    };
    const auto first = initialize();
    const auto second = initialize();
    const auto uninitialized = initialize();
    ASSERT_FALSE(uninitialized.empty());
    ASSERT_FALSE(first.empty());
    ASSERT_FALSE(second.empty());
    auto headers = [&](const std::string& session)
    {
        auto result = base;
        result.emplace("Mcp-Session-Id", session);
        result.emplace("MCP-Protocol-Version", "2025-03-26");
        return result;
    };
    for (const auto& session : {first, second})
    {
        const auto initialized = client.Post("/mcp", headers(session),
            R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "application/json");
        ASSERT_TRUE(initialized);
        ASSERT_EQ(initialized->status, 202);
    }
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
    ASSERT_TRUE(service.setAppImageEnabled(true).empty());
    response = call(list);
    ASSERT_TRUE(response);
    const auto tools = mcp::protocol::Json::parse(response->body)["result"]["tools"];
    EXPECT_EQ(std::count_if(tools.begin(), tools.end(), [](const auto& tool)
        { return tool["name"] == "get_app_image"; }), 1);
    EXPECT_NE(response->body.find("fragmentoy_status"), std::string::npos);
    response = call(invoke);
    ASSERT_TRUE(response);
    EXPECT_NE(response->body.find("stub"), std::string::npos);

    // A session initialized after the transition must not receive its old event.
    const auto initialized = client.Post("/mcp", headers(uninitialized),
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "application/json");
    ASSERT_TRUE(initialized);
    ASSERT_EQ(initialized->status, 202);
    httplib::Client inactiveStream("127.0.0.1", port);
    inactiveStream.set_read_timeout(0, 200000);
    auto inactiveHeaders = headers(uninitialized);
    inactiveHeaders.erase("Accept");
    inactiveHeaders.emplace("Accept", "text/event-stream");
    std::string inactiveData;
    inactiveStream.Get("/mcp", inactiveHeaders, [&](const char* data, std::size_t size)
    {
        inactiveData.append(data, size);
        return true;
    });
    EXPECT_EQ(inactiveData.find("notifications/tools/list_changed"), std::string::npos);

    for (const auto& session : {first, second})
    {
        httplib::Client streamClient("127.0.0.1", port);
        streamClient.set_read_timeout(3, 0);
        auto streamHeaders = headers(session);
        streamHeaders.erase("Accept");
        streamHeaders.emplace("Accept", "text/event-stream");
        std::string received;
        streamClient.Get("/mcp", streamHeaders, [&](const char* data, std::size_t size)
        {
            received.append(data, size);
            return received.find("notifications/tools/list_changed") == std::string::npos;
        });
        EXPECT_NE(received.find("notifications/tools/list_changed"), std::string::npos);
    }
    const auto deleted = client.Delete("/mcp", headers(second));
    ASSERT_TRUE(deleted);
    EXPECT_EQ(deleted->status, 204);
    ASSERT_TRUE(service.setAppImageEnabled(false).empty());
    ASSERT_TRUE(service.setAppImageEnabled(true).empty());
    ASSERT_TRUE(service.setAppImageEnabled(true).empty());
    ASSERT_TRUE(service.setAppImageEnabled(false).empty());
    response = call(list);
    ASSERT_TRUE(response);
    EXPECT_EQ(response->body.find("get_app_image"), std::string::npos);
    response = call(invoke);
    ASSERT_TRUE(response);
    EXPECT_NE(response->body.find("disabled"), std::string::npos);
    // The bounded transport queue reports saturation instead of silently dropping events.
    bool saturated = false;
    for (int i = 0; i < 1100 && !saturated; ++i)
        saturated = !service.setAppImageEnabled((i % 2) == 0).empty();
    EXPECT_TRUE(saturated);
    service.stop();
    const auto stoppedOff = service.setAppImageEnabled(false);
    const auto stoppedOn = service.setAppImageEnabled(true);
    EXPECT_TRUE(!stoppedOff.empty() || !stoppedOn.empty());
}

TEST(McpServiceTest, DisableRejectsQueuedRequestBeforeExecution)
{
    mcp::OptionalTool policy;
    policy.setEnabled(true);
    const auto accepted = policy.snapshot();
    mcp::Dispatcher dispatcher;
    mcp::DispatchResult result;
    std::thread caller([&]
    {
        result = dispatcher.submit(mcp::Command(mcp::Command::Type::Status), std::chrono::seconds(2),
            [&] { return !policy.accepts(accepted); });
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (dispatcher.pending() == 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    const auto queued = dispatcher.pending() == 1;
    policy.setEnabled(false);
    policy.setEnabled(true);
    bool executed = false;
    dispatcher.drain([&](mcp::Command)
    {
        executed = true;
        return mcp::DispatchResult{};
    });
    caller.join();
    EXPECT_TRUE(queued);
    EXPECT_FALSE(executed);
    EXPECT_FALSE(result.error.empty());
}

TEST(McpServiceTest, EncodesAnImageLargerThanTheFormer64MiBLimit)
{
    render::CapturedImage image;
    image.width = 4096;
    image.height = 4097;
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height * 4, 255);
    std::string encoded, error;
    EXPECT_TRUE(mcp::encodeBufferImage(image, encoded, error)) << error;
    EXPECT_FALSE(encoded.empty());
}
