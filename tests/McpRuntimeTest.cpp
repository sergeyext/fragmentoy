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

#include "app/McpRuntime.hpp"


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
    app::McpRuntime runtime(8765, "", false);
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Disabled);
    runtime.start();
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Failed);
    EXPECT_FALSE(runtime.getError().empty());
    runtime.stop();
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Disabled);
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
    app::McpRuntime runtime(port, "test-token", true);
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
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Stopping);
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
    runtime.getDispatcher()->drain([&](mcp::Command) { ++executed; return mcp::DispatchResult{}; });
    runtime.getDispatcher()->drainCaptures([&](mcp::Command) { ++executed; return mcp::DispatchResult{}; });
    EXPECT_EQ(executed, 0);
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Enabled);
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

    auto runtime = std::make_unique<app::McpRuntime>(port, "test-token", false);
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
    app::McpRuntime restarted(port, "test-token", false);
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
    app::McpRuntime runtime(port, "test-token", false);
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
    app::McpRuntime runtime(port, "test-token", false);
    runtime.start();
    const auto failed = waitFor([&] { return runtime.getStatus() == app::McpRuntime::Status::Failed; });
    occupied.stop();
    listener.join();
    ASSERT_TRUE(failed);
    runtime.start();
    ASSERT_TRUE(waitFor([&] { runtime.update(); return !initialize(port).empty(); }));
    EXPECT_EQ(runtime.getStatus(), app::McpRuntime::Status::Enabled);
}
