#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "Render/SpirvOptimization.hpp"


namespace Ftoy::App
{
struct ApplicationSettings
{
    bool appImageEnabled = false;
    bool loadExternalChanges = false;
    bool spirvEnabled = false;
    Render::SpirvOptimization spirvOptimization = Render::SpirvOptimization::Conservative;
    bool spirvDontInline = false;
    bool spirvDontUnroll = false;
    bool alwaysSaveIntermediates = false;
};

[[nodiscard]] bool effectiveSpirvMode(bool preference, std::optional<bool> launchOverride, bool supported);

// Empty environment values are treated as unavailable. Relative XDG paths are ignored.
[[nodiscard]] std::filesystem::path settingsPath(const std::filesystem::path& configHome, const std::filesystem::path& home);
[[nodiscard]] std::filesystem::path defaultSettingsPath();

class ApplicationSettingsStorage
{
public:
    explicit ApplicationSettingsStorage(std::filesystem::path path);
    [[nodiscard]] const ApplicationSettings& getSettings() const;
    [[nodiscard]] const std::string& getError() const;
    void save(const ApplicationSettings& settings);

private:
    std::filesystem::path path;
    ApplicationSettings settings;
    std::string error;
};

bool saveSpirvPreference(ApplicationSettingsStorage& storage, bool enabled, bool supported, bool currentMode);
}
