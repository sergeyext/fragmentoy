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

TEST_F(ApplicationSettingsTest, SpirvSettingDefaultsAndRoundTripsWithoutChangingOtherSettings)
{
    const auto path = directory / "settings.json";
    { std::ofstream file(path); file << R"({"version":1,"mcp":{"appImageEnabled":true},"loadExternalChanges":true})"; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    ASSERT_TRUE(storage.getError().empty());
    EXPECT_FALSE(storage.getSettings().spirvEnabled);
    auto settings = storage.getSettings();
    settings.spirvEnabled = true;
    storage.save(settings);
    Ftoy::App::ApplicationSettingsStorage reopened(path);
    ASSERT_TRUE(reopened.getError().empty());
    EXPECT_TRUE(reopened.getSettings().appImageEnabled);
    EXPECT_TRUE(reopened.getSettings().loadExternalChanges);
    EXPECT_TRUE(reopened.getSettings().spirvEnabled);
    const auto before = fs::last_write_time(path);
    reopened.save(reopened.getSettings());
    EXPECT_EQ(fs::last_write_time(path), before);
}

TEST_F(ApplicationSettingsTest, InvalidSpirvSettingCannotBeOverwritten)
{
    const auto path = directory / "settings.json";
    const auto contents = R"({"version":1,"mcp":{"appImageEnabled":false},"spirvEnabled":"true"})";
    { std::ofstream file(path); file << contents; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    EXPECT_FALSE(storage.getError().empty());
    EXPECT_THROW(storage.save({ false, false, true }), std::runtime_error);
    std::ifstream file(path);
    EXPECT_EQ(std::string((std::istreambuf_iterator<char>(file)), {}), contents);
}

TEST(ApplicationSettingsPolicyTest, SpirvOverrideAndCapabilityPrecedence)
{
    using Ftoy::App::effectiveSpirvMode;
    for (const bool preference : { false, true })
    {
        EXPECT_EQ(effectiveSpirvMode(preference, std::nullopt, true), preference);
        EXPECT_TRUE(effectiveSpirvMode(preference, true, true));
        EXPECT_FALSE(effectiveSpirvMode(preference, false, true));
        EXPECT_FALSE(effectiveSpirvMode(preference, std::nullopt, false));
        EXPECT_FALSE(effectiveSpirvMode(preference, true, false));
        EXPECT_FALSE(effectiveSpirvMode(preference, false, false));
    }
}

TEST_F(ApplicationSettingsTest, SpirvPreferenceChangesOnlyOnExplicitSupportedModeChange)
{
    const auto path = directory / "settings.json";
    Ftoy::App::ApplicationSettingsStorage storage(path);
    auto saved = storage.getSettings();
    saved.spirvEnabled = true;
    storage.save(saved);
    const auto before = fs::last_write_time(path);
    EXPECT_FALSE(Ftoy::App::saveSpirvPreference(storage, false, false, false));
    EXPECT_TRUE(storage.getSettings().spirvEnabled);
    EXPECT_FALSE(Ftoy::App::saveSpirvPreference(storage, false, true, false));
    EXPECT_EQ(fs::last_write_time(path), before);
    EXPECT_TRUE(Ftoy::App::saveSpirvPreference(storage, false, true, true));
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().spirvEnabled);
    EXPECT_TRUE(Ftoy::App::saveSpirvPreference(storage, true, true, false));
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().spirvEnabled);
}

TEST_F(ApplicationSettingsTest, SpirvPreferenceWriteFailureDoesNotChangeStoredSettings)
{
    const auto blocker = directory / "file";
    Ftoy::App::ApplicationSettingsStorage storage(blocker / "settings.json");
    { std::ofstream file(blocker); file << "x"; }
    EXPECT_THROW((void)Ftoy::App::saveSpirvPreference(storage, true, true, false), std::exception);
    EXPECT_FALSE(storage.getSettings().spirvEnabled);
}

TEST_F(ApplicationSettingsTest, SpirvOptionsDefaultAndRoundTripIndependentlyOfEnableFlag)
{
    using Ftoy::Render::SpirvOptimization;
    const auto path = directory / "settings.json";
    { std::ofstream file(path); file << R"({"version":1,"mcp":{"appImageEnabled":true},"spirvEnabled":true})"; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    ASSERT_TRUE(storage.getError().empty());
    EXPECT_EQ(storage.getSettings().spirvOptimization, SpirvOptimization::Conservative);
    EXPECT_FALSE(storage.getSettings().spirvDontInline);
    for (const auto profile : { SpirvOptimization::Performance, SpirvOptimization::Size,
                                SpirvOptimization::Conservative })
    {
        auto settings = storage.getSettings();
        settings.spirvOptimization = profile;
        settings.spirvDontInline = true;
        storage.save(settings);
        Ftoy::App::ApplicationSettingsStorage reopened(path);
        ASSERT_TRUE(reopened.getError().empty());
        EXPECT_EQ(reopened.getSettings().spirvOptimization, profile);
        EXPECT_TRUE(reopened.getSettings().spirvDontInline);
        EXPECT_TRUE(reopened.getSettings().appImageEnabled);
        EXPECT_TRUE(reopened.getSettings().spirvEnabled);
    }
    EXPECT_TRUE(Ftoy::App::saveSpirvPreference(storage, false, true, true));
    Ftoy::App::ApplicationSettingsStorage disabled(path);
    ASSERT_TRUE(disabled.getError().empty());
    EXPECT_FALSE(disabled.getSettings().spirvEnabled);
    EXPECT_EQ(disabled.getSettings().spirvOptimization, SpirvOptimization::Conservative);
    EXPECT_TRUE(disabled.getSettings().spirvDontInline);
    const auto before = fs::last_write_time(path);
    disabled.save(disabled.getSettings());
    EXPECT_EQ(fs::last_write_time(path), before);
    auto changed = disabled.getSettings();
    changed.spirvDontInline = false;
    disabled.save(changed);
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().spirvDontInline);
}

TEST_F(ApplicationSettingsTest, DontUnrollDefaultsAndPersistsIndependently)
{
    const auto path = directory / "settings.json";
    { std::ofstream file(path); file << R"({"version":1,"mcp":{"appImageEnabled":true},"spirvDontInline":true})"; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    ASSERT_TRUE(storage.getError().empty());
    EXPECT_FALSE(storage.getSettings().spirvDontUnroll);
    auto settings = storage.getSettings();
    settings.spirvDontUnroll = true;
    storage.save(settings);
    Ftoy::App::ApplicationSettingsStorage reopened(path);
    ASSERT_TRUE(reopened.getError().empty());
    EXPECT_TRUE(reopened.getSettings().spirvDontUnroll);
    EXPECT_TRUE(reopened.getSettings().spirvDontInline);
    EXPECT_FALSE(reopened.getSettings().spirvEnabled);
    settings = reopened.getSettings();
    settings.spirvDontInline = false;
    reopened.save(settings);
    EXPECT_TRUE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().spirvDontUnroll);
    settings.spirvDontUnroll = false;
    reopened.save(settings);
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().spirvDontUnroll);
}

TEST_F(ApplicationSettingsTest, AlwaysSaveIntermediatesDefaultsAndPersists)
{
    const auto path = directory / "settings.json";
    Ftoy::App::ApplicationSettingsStorage defaults(path);
    EXPECT_FALSE(defaults.getSettings().alwaysSaveIntermediates);
    { std::ofstream file(path); file << R"({"version":1,"mcp":{"appImageEnabled":false},"spirvDontUnroll":true})"; }
    Ftoy::App::ApplicationSettingsStorage storage(path);
    ASSERT_TRUE(storage.getError().empty());
    EXPECT_FALSE(storage.getSettings().alwaysSaveIntermediates);
    auto settings = storage.getSettings();
    settings.alwaysSaveIntermediates = true;
    storage.save(settings);
    Ftoy::App::ApplicationSettingsStorage reopened(path);
    ASSERT_TRUE(reopened.getError().empty());
    EXPECT_TRUE(reopened.getSettings().alwaysSaveIntermediates);
    EXPECT_TRUE(reopened.getSettings().spirvDontUnroll);
    settings = reopened.getSettings();
    settings.alwaysSaveIntermediates = false;
    reopened.save(settings);
    EXPECT_FALSE(Ftoy::App::ApplicationSettingsStorage(path).getSettings().alwaysSaveIntermediates);
}

TEST_F(ApplicationSettingsTest, AlwaysSaveIntermediatesWriteFailureDoesNotChangeStoredSettings)
{
    const auto blocker = directory / "file";
    Ftoy::App::ApplicationSettingsStorage storage(blocker / "settings.json");
    { std::ofstream file(blocker); file << "x"; }
    auto settings = storage.getSettings();
    settings.alwaysSaveIntermediates = true;
    EXPECT_THROW(storage.save(settings), std::exception);
    EXPECT_FALSE(storage.getSettings().alwaysSaveIntermediates);
}

TEST_F(ApplicationSettingsTest, InvalidSpirvOptionsCannotBeOverwritten)
{
    const auto path = directory / "settings.json";
    for (const auto* contents : {
        R"({"version":1,"mcp":{"appImageEnabled":true},"spirvOptimization":"unknown"})",
        R"({"version":1,"mcp":{"appImageEnabled":true},"spirvOptimization":2})",
        R"({"version":1,"mcp":{"appImageEnabled":true},"spirvDontInline":"true"})",
        R"({"version":1,"mcp":{"appImageEnabled":true},"spirvDontUnroll":"true"})",
        R"({"version":1,"mcp":{"appImageEnabled":true},"alwaysSaveIntermediates":"true"})" })
    {
        { std::ofstream file(path); file << contents; }
        Ftoy::App::ApplicationSettingsStorage storage(path);
        EXPECT_FALSE(storage.getError().empty());
        EXPECT_THROW(storage.save({ true }), std::runtime_error);
        std::ifstream file(path);
        EXPECT_EQ(std::string((std::istreambuf_iterator<char>(file)), {}), contents);
    }
}
