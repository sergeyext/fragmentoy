#include <chrono>
#include <future>
#include <memory>
#include <thread>

#if defined(__linux__)
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <gtest/gtest.h>
#include <httplib.h>

#include "App/McpRuntime.hpp"
#include "BrowserBridge/Server.hpp"


using namespace std::chrono_literals;

static bool waitFor(const std::function<bool()>& condition)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (condition())
            return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

static std::string initialize(const int port)
{
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(0, 100000);
    client.set_read_timeout(1, 0);
    const httplib::Headers headers {{"Authorization", "Bearer test-token"},
        {"Accept", "application/json, text/event-stream"}};
    const auto response = client.Post("/mcp", headers,
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26",)"
        R"("capabilities":{},"clientInfo":{"name":"test","version":"1"}}})", "application/json");
    return response && response->status == 200 ? response->get_header_value("Mcp-Session-Id") : "";
}

TEST(McpRuntimeTest, DisabledByDefaultAndRejectsEmptyToken)
{
    Ftoy::App::McpRuntime runtime(8765, "", false);
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Disabled);
    runtime.start();
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Failed);
    EXPECT_FALSE(runtime.getError().empty());
    runtime.stop();
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Disabled);
}

TEST(McpRuntimeTest, RestartsWithFreshAuthenticatedSessionsAndCancelsBothQueues)
{
    httplib::Server reserve;
    reserve.set_socket_options([](socket_t) {});
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread reservedListener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    reservedListener.join();
    Ftoy::App::McpRuntime runtime(port, "test-token", true);
    runtime.start();
    runtime.start();
    std::string first;
    ASSERT_TRUE(waitFor([&] { first = initialize(port); return !first.empty(); }));
    const httplib::Headers headers {{"Authorization", "Bearer test-token"},
        {"Accept", "application/json, text/event-stream"}, {"Mcp-Session-Id", first},
        {"MCP-Protocol-Version", "2025-03-26"}};
    httplib::Client client("127.0.0.1", port);
    ASSERT_TRUE(client.Post("/mcp", headers, R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
        "application/json"));
    const auto invoke = [&](const std::string& name)
    {
        httplib::Client caller("127.0.0.1", port);
        caller.set_read_timeout(3, 0);
        return caller.Post("/mcp", headers, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"" + name + "\",\"arguments\":{}}}", "application/json");
    };
    auto normal = std::async(std::launch::async, [&] { return invoke("fragmentoy_status"); });
    auto capture = std::async(std::launch::async, [&] { return invoke("get_app_image"); });
    ASSERT_TRUE(waitFor([&] { return runtime.getDispatcher()->pending() == 2; }));
    runtime.stop();
    runtime.stop();
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Stopping);
    ASSERT_EQ(normal.wait_for(1s), std::future_status::ready);
    ASSERT_EQ(capture.wait_for(1s), std::future_status::ready);
    for (auto* future : {&normal, &capture})
    {
        const auto response = future->get();
        if (response)
            EXPECT_NE(response->body.find("shutting down"), std::string::npos) << response->body;
        else
            EXPECT_NE(response.error(), httplib::Error::Success);
    }
    runtime.start();
    ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getDispatcher() != nullptr; }));
    auto staleStatus = 0;
    ASSERT_TRUE(waitFor([&]
    {
        httplib::Client staleClient("127.0.0.1", port);
        staleClient.set_connection_timeout(0, 100000);
        staleClient.set_read_timeout(1, 0);
        const auto response = staleClient.Post("/mcp", headers,
            R"({"jsonrpc":"2.0","id":5,"method":"tools/list","params":{}})", "application/json");
        if (!response)
            return false;
        staleStatus = response->status;
        return true;
    }));
    EXPECT_EQ(staleStatus, 404);
    std::string second;
    ASSERT_TRUE(waitFor([&] { runtime.update(); second = initialize(port); return !second.empty(); }));
    EXPECT_FALSE(second.empty());
    auto executed = 0;
    runtime.getDispatcher()->drain([&](Ftoy::Mcp::Command) { ++executed; return Ftoy::Mcp::DispatchResult{}; });
    runtime.getDispatcher()->drainCaptures([&](Ftoy::Mcp::Command) { ++executed; return Ftoy::Mcp::DispatchResult{}; });
    EXPECT_EQ(executed, 0);
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Enabled);
    for (int i = 0; i < 5; ++i)
    {
        runtime.stop();
        runtime.start();
        ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getDispatcher() != nullptr; }));
        ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
    }
}

#if defined(__linux__)
TEST(McpRuntimeTest, SlowHttpClientDoesNotBlockStopOrRestart)
{
    httplib::Server reserve;
    reserve.set_socket_options([](socket_t) {});
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    listener.join();

    auto runtime = std::make_unique<Ftoy::App::McpRuntime>(port, "test-token", false);
    runtime->start();
    ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
    const auto socketFd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GE(socketFd, 0);
    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const auto connected = connect(socketFd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
    const char request[] = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 100\r\n\r\n{";
    const auto sent = connected && send(socketFd, request, sizeof(request) - 1, 0) == sizeof(request) - 1;
    if (!sent)
    {
        close(socketFd);
        FAIL() << "Could not send partial HTTP request";
    }
    std::this_thread::sleep_for(50ms);
    const auto before = std::chrono::steady_clock::now();
    runtime->stop();
    const auto elapsed = std::chrono::steady_clock::now() - before;
    EXPECT_LT(elapsed, 500ms);
    const auto exitBefore = std::chrono::steady_clock::now();
    runtime.reset();
    const auto exitElapsed = std::chrono::steady_clock::now() - exitBefore;
    EXPECT_LT(exitElapsed, 3s);
    Ftoy::App::McpRuntime restarted(port, "test-token", false);
    restarted.start();
    const auto connectedAgain = waitFor([&] { return !initialize(port).empty(); });
    close(socketFd);
    ASSERT_TRUE(connectedAgain);
}
#endif

TEST(McpRuntimeTest, ImmediateStopAndRestartDoesNotHang)
{
    httplib::Server reserve;
    reserve.set_socket_options([](socket_t) {});
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    listener.join();
    Ftoy::App::McpRuntime runtime(port, "test-token", false);
    for (int i = 0; i < 10; ++i)
    {
        runtime.start();
        runtime.stop();
        runtime.start();
        ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getDispatcher() != nullptr; }));
        runtime.stop();
    }
    runtime.start();
    ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getDispatcher() != nullptr; }));
    ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
}

TEST(McpRuntimeTest, OccupiedPortFailsAndCanBeRetried)
{
    httplib::Server occupied;
    occupied.set_socket_options([](socket_t) {});
    const auto port = occupied.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { occupied.listen_after_bind(); });
    occupied.wait_until_ready();
    Ftoy::App::McpRuntime runtime(port, "test-token", false);
    runtime.start();
    const auto failed = waitFor([&] { return runtime.getStatus() == Ftoy::App::McpRuntime::Status::Failed; });
    occupied.stop();
    listener.join();
    ASSERT_TRUE(failed);
    runtime.start();
    ASSERT_TRUE(waitFor([&] { runtime.update(); return !initialize(port).empty(); }));
    EXPECT_EQ(runtime.getStatus(), Ftoy::App::McpRuntime::Status::Enabled);
}

TEST(McpRuntimeTest, SecurityAndCapturePreferenceSurviveRepeatedGenerations)
{
    httplib::Server reserve;
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    listener.join();

    Ftoy::App::McpRuntime runtime(port, "test-token", false);
    constexpr auto list = R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})";
    constexpr auto capture = R"({"jsonrpc":"2.0","id":3,"method":"tools/call",)"
        R"("params":{"name":"get_app_image","arguments":{}}})";
    for (int generation = 0; generation < 3; ++generation)
    {
        const auto enabled = generation == 1;
        runtime.setAppImageEnabled(enabled);
        runtime.start();
        std::string session;
        ASSERT_TRUE(waitFor([&] { runtime.update(); session = initialize(port); return !session.empty(); }));
        httplib::Client client("127.0.0.1", port);
        client.set_read_timeout(3, 0);
        const httplib::Headers base {{"Authorization", "Bearer test-token"},
            {"Accept", "application/json, text/event-stream"}, {"Mcp-Session-Id", session},
            {"MCP-Protocol-Version", "2025-03-26"}};
        auto badHeaders = base;
        badHeaders.erase("Authorization");
        auto response = client.Post("/mcp", badHeaders, list, "application/json");
        ASSERT_TRUE(response);
        EXPECT_EQ(response->status, 401);
        badHeaders = base;
        badHeaders.erase("Authorization");
        badHeaders.emplace("Authorization", "Bearer wrong");
        response = client.Post("/mcp", badHeaders, list, "application/json");
        ASSERT_TRUE(response);
        EXPECT_EQ(response->status, 401);
        badHeaders = base;
        badHeaders.emplace("Host", "invalid.example");
        response = client.Post("/mcp", badHeaders, list, "application/json");
        ASSERT_TRUE(response);
        EXPECT_EQ(response->status, 403);
        badHeaders = base;
        badHeaders.emplace("Origin", "https://invalid.example");
        response = client.Post("/mcp", badHeaders, list, "application/json");
        ASSERT_TRUE(response);
        EXPECT_EQ(response->status, 400);
        response = client.Post("/mcp", base, R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
            "application/json");
        ASSERT_TRUE(response);
        ASSERT_EQ(response->status, 202);
        response = client.Post("/mcp", base, list, "application/json");
        ASSERT_TRUE(response);
        ASSERT_EQ(response->status, 200);
        EXPECT_EQ(response->body.find("get_app_image") != std::string::npos, enabled);
        runtime.setAppImageEnabled(false);
        response = client.Post("/mcp", base, capture, "application/json");
        ASSERT_TRUE(response);
        EXPECT_NE(response->body.find("disabled"), std::string::npos);
        EXPECT_EQ(runtime.getDispatcher()->pending(), 0);
        runtime.setAppImageEnabled(true);
        response = client.Post("/mcp", base, list, "application/json");
        ASSERT_TRUE(response);
        EXPECT_NE(response->body.find("get_app_image"), std::string::npos);
        runtime.stop();
        ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getStatus() == Ftoy::App::McpRuntime::Status::Disabled; }));
        response = client.Post("/mcp", base, list, "application/json");
        EXPECT_FALSE(response);
    }
}

TEST(McpRuntimeTest, ActiveEventStreamClosesOnStopAndPortCanBeReused)
{
    httplib::Server reserve;
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread listener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    listener.join();

    Ftoy::App::McpRuntime runtime(port, "test-token", false);
    runtime.start();
    std::string session;
    ASSERT_TRUE(waitFor([&] { session = initialize(port); return !session.empty(); }));
    const httplib::Headers headers {{"Authorization", "Bearer test-token"},
        {"Accept", "application/json, text/event-stream"}, {"Mcp-Session-Id", session},
        {"MCP-Protocol-Version", "2025-03-26"}};
    httplib::Client client("127.0.0.1", port);
    const auto initialized = client.Post("/mcp", headers,
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "application/json");
    ASSERT_TRUE(initialized);
    ASSERT_EQ(initialized->status, 202);
    std::promise<int> streamStatus;
    auto streamReady = streamStatus.get_future();
    auto stream = std::async(std::launch::async, [&]
    {
        httplib::Client streamClient("127.0.0.1", port);
        streamClient.set_read_timeout(3, 0);
        return streamClient.Get("/mcp", headers,
            [&](const httplib::Response& response) { streamStatus.set_value(response.status); return true; },
            [](const char*, std::size_t) { return true; });
    });
    ASSERT_EQ(streamReady.wait_for(2s), std::future_status::ready);
    ASSERT_EQ(streamReady.get(), 200);
    runtime.stop();
    EXPECT_EQ(stream.wait_for(2s), std::future_status::ready);
    runtime.start();
    ASSERT_TRUE(waitFor([&] { runtime.update(); return runtime.getDispatcher() != nullptr; }));
    ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
    if (stream.wait_for(0s) == std::future_status::ready)
        stream.get();
}

TEST(McpRuntimeTest, BrowserBridgeLifecycleIsIndependent)
{
    httplib::Server reserve;
    const auto port = reserve.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread reservedListener([&] { reserve.listen_after_bind(); });
    reserve.wait_until_ready();
    reserve.stop();
    reservedListener.join();

    Ftoy::App::McpRuntime runtime(port, "test-token", false);
    Ftoy::BrowserBridge::Server bridge(18766);
    ASSERT_TRUE(bridge.start());
    runtime.start();
    ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
    bridge.stop();
    ASSERT_TRUE(waitFor([&] { return !initialize(port).empty(); }));
    ASSERT_TRUE(bridge.start());
    runtime.stop();
    httplib::ws::WebSocketClient client("ws://127.0.0.1:18766/",
        {{"Origin", "moz-extension://12345678-1234-1234-1234-123456789abc"}});
    ASSERT_TRUE(client.connect());
    ASSERT_TRUE(client.send(R"({"version":1,"id":"1","method":"import_project"})"));
    std::string reply;
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    const auto request = bridge.takeRequest();
    ASSERT_TRUE(request);
    bridge.respond(request->token, "error");
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    bridge.stop();
}
