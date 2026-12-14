#pragma once

#include <filesystem>
#include <string>


namespace Ftoy::App
{
struct ApplicationSettings
{
    bool appImageEnabled = false;
    bool loadExternalChanges = false;
};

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
}
