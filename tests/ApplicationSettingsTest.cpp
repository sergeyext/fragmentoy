#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include "App/ApplicationSettings.hpp"


namespace fs = std::filesystem;

class ApplicationSettingsTest : public ::testing::Test
{
protected:
    fs::path directory;

    void SetUp() override
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = fs::temp_directory_path() / ("fragmentoy-settings-test-" + std::to_string(stamp));
        ASSERT_TRUE(fs::create_directory(directory));
    }

    void TearDown() override
    {
        std::error_code error;
        fs::remove_all(directory, error);
    }
};

TEST_F(ApplicationSettingsTest, DefaultsAndRoundTrip)
{
    const auto path = directory / "config" / "settings.json";
    Ftoy::App::ApplicationSettingsStorage storage(path);
    EXPECT_TRUE(storage.getError().empty());
    EXPECT_FALSE(storage.getSettings().appImageEnabled);
    EXPECT_FALSE(storage.getSettings().loadExternalChanges);
    storage.save({ true });
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().appImageEnabled);
    storage.save({ false });
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().appImageEnabled);
}

TEST_F(ApplicationSettingsTest, ExternalChangesSettingIsBackwardCompatibleAndPersistsIndependently)
{
    const auto path = directory / "settings.json";
    { std::ofstream file(path); file << R"({"version":1,"mcp":{"appImageEnabled":true}})"; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    ASSERT_TRUE(storage.getError().empty());
    EXPECT_TRUE(storage.getSettings().appImageEnabled);
    EXPECT_FALSE(storage.getSettings().loadExternalChanges);
    storage.save({ true, true });
    Ftoy::App::ApplicationSettingsStorage reopened(path);
    ASSERT_TRUE(reopened.getError().empty());
    EXPECT_TRUE(reopened.getSettings().appImageEnabled);
    EXPECT_TRUE(reopened.getSettings().loadExternalChanges);
    reopened.save({ true, false });
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().loadExternalChanges);
}

TEST_F(ApplicationSettingsTest, InvalidSettingsArePreservedAndCannotBeOverwritten)
{
    const auto path = directory / "settings.json";
    for (const auto* contents : {"{", R"({"version":2,"mcp":{"appImageEnabled":true}})",
             R"({"version":1,"mcp":{"appImageEnabled":"true"}})",
             R"({"version":1,"mcp":{"appImageEnabled":true},"loadExternalChanges":"true"})"})
    {
        { std::ofstream file(path); file << contents; }
        Ftoy::App::ApplicationSettingsStorage storage(path);
        EXPECT_FALSE(storage.getError().empty());
        EXPECT_FALSE(storage.getSettings().appImageEnabled);
        EXPECT_THROW(storage.save({ true }), std::runtime_error);
        std::ifstream file(path);
        const std::string result((std::istreambuf_iterator<char>(file)), {});
        EXPECT_EQ(result, contents);
    }
}

TEST_F(ApplicationSettingsTest, ResolvesAbsoluteConfigAndRejectsUnavailableLocation)
{
#ifdef _WIN32
    EXPECT_EQ(Ftoy::App::settingsPath(directory, {}), directory / "Fragmentoy" / "settings.json");
    EXPECT_THROW((void)Ftoy::App::settingsPath("relative", {}), std::runtime_error);
#else
    EXPECT_EQ(Ftoy::App::settingsPath(directory, {}), directory / "fragmentoy" / "settings.json");
    EXPECT_EQ(Ftoy::App::settingsPath("relative", directory), directory / ".config" / "fragmentoy" / "settings.json");
    EXPECT_THROW((void)Ftoy::App::settingsPath("relative", {}), std::runtime_error);
#endif
}

TEST_F(ApplicationSettingsTest, WriteFailureLeavesStateUnchanged)
{
    const auto blocker = directory / "file";
    Ftoy::App::ApplicationSettingsStorage storage(blocker / "settings.json");
    ASSERT_TRUE(storage.getError().empty());
    { std::ofstream file(blocker); file << "x"; }
    EXPECT_THROW(storage.save({ true }), std::exception);
    EXPECT_FALSE(storage.getSettings().appImageEnabled);
}

TEST_F(ApplicationSettingsTest, InvalidFileRequiresRepairAndRestartBeforeSaving)
{
    const auto path = directory / "settings.json";
    { std::ofstream file(path); file << "broken"; }
    Ftoy::App::ApplicationSettingsStorage first(path);
    ASSERT_FALSE(first.getError().empty());
    try
    {
        first.save({ true });
        FAIL() << "Saving an invalid settings file should fail";
    }
    catch (const std::exception& error)
    {
        EXPECT_NE(std::string(error.what()).find("restart"), std::string::npos);
    }
    fs::remove(path);
    Ftoy::App::ApplicationSettingsStorage restarted(path);
    ASSERT_TRUE(restarted.getError().empty());
    restarted.save({ true });
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().appImageEnabled);
}
