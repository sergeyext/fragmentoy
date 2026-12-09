#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include "App/BrowserImport.hpp"
#include "BrowserBridge/Server.hpp"


TEST(BrowserBridgeImport, TransfersIntoRealSessionWithoutCompilingSource)
{
    const auto directory = std::filesystem::temp_directory_path() /
        ("fragmentoy-bridge-import-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(directory));
    Ftoy::App::ProjectSession session(FRAGMENTOY_RESOURCES);
    session.save(directory / "old.json");
    Ftoy::App::BrowserImport importer(session);
    Ftoy::BrowserBridge::Server server(18767);
    ASSERT_TRUE(server.start());
    httplib::ws::WebSocketClient client("ws://127.0.0.1:18767/",
        {{"Origin", "moz-extension://12345678-1234-1234-1234-123456789abc"}});
    ASSERT_TRUE(client.connect());
    ASSERT_TRUE(client.send(R"({"version":1,"id":"1","method":"export_project",)"
        R"("project":{"renderpass":[{"name":"Image","type":"image","code":"invalid GLSL",)"
        R"("inputs":[],"outputs":[]}]}})"));
    std::string reply;
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(nlohmann::json::parse(reply).at("status"), "pending");
    const auto request = server.takeRequest();
    ASSERT_TRUE(request);
    bool reset = false;
    const auto pending = Ftoy::App::handleBrowserImportRequest(importer, server, *request, [&] { reset = true; });
    ASSERT_TRUE(pending);
    EXPECT_FALSE(*pending);
    EXPECT_TRUE(reset);
    ASSERT_EQ(client.read(reply), httplib::ws::Text);
    EXPECT_EQ(nlohmann::json::parse(reply).at("status"), "success");
    EXPECT_EQ(session.getProject().image.source, "invalid GLSL");
    EXPECT_TRUE(session.getPath().empty());
    EXPECT_TRUE(session.isDirty());
    server.stop();
    std::error_code error;
    std::filesystem::remove_all(directory, error);
}
