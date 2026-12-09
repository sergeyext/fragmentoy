#include <chrono>
#include <future>
#include <thread>

#include <gtest/gtest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include "BrowserBridge/Server.hpp"


using namespace std::chrono_literals;
using Ftoy::BrowserBridge::Server;
using Json = nlohmann::json;
static constexpr auto origin = "moz-extension://12345678-1234-1234-1234-123456789abc";

TEST(BrowserBridge, RejectsInvalidOriginsAndHandlesOneRequest)
{
    Server server(18766);
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient missing("ws://127.0.0.1:18766/");
    EXPECT_FALSE(missing.connect());
    httplib::ws::WebSocketClient web("ws://127.0.0.1:18766/", {{"Origin", "https://example.com"}});
    EXPECT_FALSE(web.connect());
    httplib::ws::WebSocketClient client("ws://127.0.0.1:18766/", {{"Origin", origin}});
    ASSERT_TRUE(client.connect());
    ASSERT_TRUE(client.send(R"({"version":1,"id":"1","method":"export_project","project":{"renderpass":[]}})"));
    std::string reply;
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(Json::parse(reply).at("status"), "pending");
    const auto request = server.takeRequest();
    ASSERT_TRUE(request);
    EXPECT_EQ(request->id, "1");
    EXPECT_EQ(request->method, "export_project");
    EXPECT_EQ(Json::parse(request->project).at("renderpass"), Json::array());
    server.respond(request->token, "awaiting_user");
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(Json::parse(reply).at("status"), "awaiting_user");
    server.respond(request->token, "success");
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(Json::parse(reply).at("status"), "success");
    client.close();
    server.stop();
    EXPECT_FALSE(server.isRunning());
    ASSERT_TRUE(server.start());
    server.stop();
}

TEST(BrowserBridge, ReturnsErrorForUnsupportedMethod)
{
    Server server(18766);
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient client("ws://127.0.0.1:18766/", {{"Origin", origin}});
    ASSERT_TRUE(client.connect());
    ASSERT_TRUE(client.send(R"({"version":1,"id":"bad","method":"unknown"})"));
    std::string reply;
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(Json::parse(reply).at("status"), "error");
    EXPECT_FALSE(server.takeRequest());
    client.close();
    server.stop();
}

TEST(BrowserBridge, StopWakesPendingOperation)
{
    Server server(18766);
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient client("ws://127.0.0.1:18766/", {{"Origin", origin}});
    ASSERT_TRUE(client.connect());
    ASSERT_TRUE(client.send(R"({"version":1,"id":"wait","method":"import_project"})"));
    std::string reply;
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    ASSERT_TRUE(server.takeRequest());
    server.stop();
    EXPECT_FALSE(server.isRunning());
}

TEST(BrowserBridge, IgnoresOldOperationAfterRestartWithReusedWireId)
{
    Server server(18766);
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient first("ws://127.0.0.1:18766/", {{"Origin", origin}});
    ASSERT_TRUE(first.connect());
    ASSERT_TRUE(first.send(R"({"version":1,"id":"1","method":"import_project"})"));
    std::string reply;
    ASSERT_EQ(first.read(reply), httplib::ws::Text);
    const auto old = server.takeRequest();
    ASSERT_TRUE(old);
    server.stop();
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient second("ws://127.0.0.1:18766/", {{"Origin", origin}});
    ASSERT_TRUE(second.connect());
    ASSERT_TRUE(second.send(R"({"version":1,"id":"1","method":"import_project"})"));
    ASSERT_EQ(second.read(reply), httplib::ws::Text);
    const auto current = server.takeRequest();
    ASSERT_TRUE(current);
    EXPECT_NE(old->token, current->token);
    server.respond(old->token, "error", "stale");
    server.respond(current->token, "success");
    ASSERT_EQ(second.read(reply), httplib::ws::Text);
    EXPECT_EQ(Json::parse(reply).at("status"), "success");
    server.stop();
}
