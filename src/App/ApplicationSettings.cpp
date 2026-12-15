#include <fstream>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <nlohmann/json.hpp>

#include "Project/AtomicFile.hpp"

#include "ApplicationSettings.hpp"


namespace Ftoy::App
{
bool effectiveSpirvMode(const bool preference, const std::optional<bool> launchOverride, const bool supported)
{
    return supported && launchOverride.value_or(preference);
}

std::filesystem::path settingsPath(const std::filesystem::path& configHome, const std::filesystem::path& home)
{
#ifdef _WIN32
    (void)home;
    if (!configHome.is_absolute())
        throw std::runtime_error("LOCALAPPDATA is unavailable or not absolute");
    return configHome / "Fragmentoy" / "settings.json";
#else
    if (configHome.is_absolute())
        return configHome / "fragmentoy" / "settings.json";
    if (!home.is_absolute())
        throw std::runtime_error("HOME is unavailable or not absolute");
    return home / ".config" / "fragmentoy" / "settings.json";
#endif
}

std::filesystem::path defaultSettingsPath()
{
#ifdef _WIN32
    const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (size == 0)
        throw std::runtime_error("LOCALAPPDATA is unavailable");
    std::wstring value(size, L'\0');
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", value.data(), size);
    if (length == 0 || length >= size)
        throw std::runtime_error("Cannot read LOCALAPPDATA");
    value.resize(length);
    return settingsPath(value, {});
#else
    const auto* configHome = std::getenv("XDG_CONFIG_HOME");
    const auto* home = std::getenv("HOME");
    return settingsPath(configHome != nullptr ? configHome : "", home != nullptr ? home : "");
#endif
}

ApplicationSettingsStorage::ApplicationSettingsStorage(std::filesystem::path path) : path(std::move(path))
{
    try
    {
        if (this->path.empty() || !this->path.is_absolute())
            throw std::runtime_error("Settings path is unavailable or not absolute");
        std::error_code ec;
        const auto exists = std::filesystem::exists(this->path, ec);
        if (ec)
            throw std::runtime_error("Cannot inspect settings file: " + ec.message());
        if (!exists)
            return;
        std::ifstream file(this->path, std::ios::binary);
        if (!file)
            throw std::runtime_error("Cannot open settings file");
        const auto root = nlohmann::json::parse(file);
        if (!root.is_object() || !root.contains("version") || !root["version"].is_number_integer() ||
            root["version"] != 1 || !root.contains("mcp") || !root["mcp"].is_object() ||
            !root["mcp"].contains("appImageEnabled") || !root["mcp"]["appImageEnabled"].is_boolean() ||
            (root.contains("loadExternalChanges") && !root["loadExternalChanges"].is_boolean()) ||
            (root.contains("spirvEnabled") && !root["spirvEnabled"].is_boolean()))
            throw std::runtime_error("Malformed or unsupported settings file");
        settings.appImageEnabled = root["mcp"]["appImageEnabled"].get<bool>();
        settings.loadExternalChanges = root.value("loadExternalChanges", false);
        settings.spirvEnabled = root.value("spirvEnabled", false);
    }
    catch (const std::exception& exception)
    {
        error = std::string("Cannot load application settings: ") + exception.what();
    }
}

const ApplicationSettings& ApplicationSettingsStorage::getSettings() const
{
    return settings;
}

const std::string& ApplicationSettingsStorage::getError() const
{
    return error;
}

void ApplicationSettingsStorage::save(const ApplicationSettings& newSettings)
{
    if (!error.empty())
        throw std::runtime_error(error + "; repair or remove the file and restart Fragmentoy before saving");
    if (settings.appImageEnabled == newSettings.appImageEnabled &&
        settings.loadExternalChanges == newSettings.loadExternalChanges &&
        settings.spirvEnabled == newSettings.spirvEnabled)
        return;
    std::filesystem::create_directories(path.parent_path());
    const nlohmann::json root = {
        {"version", 1},
        {"mcp", {{"appImageEnabled", newSettings.appImageEnabled}}},
        {"loadExternalChanges", newSettings.loadExternalChanges},
        {"spirvEnabled", newSettings.spirvEnabled}
    };
    Project::writeAtomically(path, root.dump(2) + "\n");
    settings = newSettings;
}

bool saveSpirvPreference(ApplicationSettingsStorage& storage, const bool enabled, const bool supported,
    const bool currentMode)
{
    if (!supported || enabled == currentMode)
        return false;
    auto settings = storage.getSettings();
    settings.spirvEnabled = enabled;
    storage.save(settings);
    return true;
}
}
