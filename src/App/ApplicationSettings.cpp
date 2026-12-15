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
static Render::SpirvOptimization parseSpirvOptimization(const std::string& value)
{
    using Render::SpirvOptimization;
    if (value == "conservative")
        return SpirvOptimization::Conservative;
    if (value == "performance")
        return SpirvOptimization::Performance;
    if (value == "size")
        return SpirvOptimization::Size;
    throw std::runtime_error("Invalid SPIR-V optimization profile");
}

static const char* spirvOptimizationName(const Render::SpirvOptimization value)
{
    using Render::SpirvOptimization;
    switch (value)
    {
    case SpirvOptimization::Conservative: return "conservative";
    case SpirvOptimization::Performance: return "performance";
    case SpirvOptimization::Size: return "size";
    }
    throw std::runtime_error("Invalid SPIR-V optimization profile");
}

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
            (root.contains("spirvEnabled") && !root["spirvEnabled"].is_boolean()) ||
            (root.contains("spirvOptimization") && !root["spirvOptimization"].is_string()) ||
            (root.contains("spirvDontInline") && !root["spirvDontInline"].is_boolean()) ||
            (root.contains("spirvDontUnroll") && !root["spirvDontUnroll"].is_boolean()) ||
            (root.contains("alwaysSaveIntermediates") && !root["alwaysSaveIntermediates"].is_boolean()))
            throw std::runtime_error("Malformed or unsupported settings file");
        const auto optimization = parseSpirvOptimization(root.value("spirvOptimization", std::string("conservative")));
        settings.appImageEnabled = root["mcp"]["appImageEnabled"].get<bool>();
        settings.loadExternalChanges = root.value("loadExternalChanges", false);
        settings.spirvEnabled = root.value("spirvEnabled", false);
        settings.spirvOptimization = optimization;
        settings.spirvDontInline = root.value("spirvDontInline", false);
        settings.spirvDontUnroll = root.value("spirvDontUnroll", false);
        settings.alwaysSaveIntermediates = root.value("alwaysSaveIntermediates", false);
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
        settings.spirvEnabled == newSettings.spirvEnabled &&
        settings.spirvOptimization == newSettings.spirvOptimization &&
        settings.spirvDontInline == newSettings.spirvDontInline &&
        settings.spirvDontUnroll == newSettings.spirvDontUnroll &&
        settings.alwaysSaveIntermediates == newSettings.alwaysSaveIntermediates)
        return;
    std::filesystem::create_directories(path.parent_path());
    const nlohmann::json root = {
        {"version", 1},
        {"mcp", {{"appImageEnabled", newSettings.appImageEnabled}}},
        {"loadExternalChanges", newSettings.loadExternalChanges},
        {"spirvEnabled", newSettings.spirvEnabled},
        {"spirvOptimization", spirvOptimizationName(newSettings.spirvOptimization)},
        {"spirvDontInline", newSettings.spirvDontInline},
        {"spirvDontUnroll", newSettings.spirvDontUnroll},
        {"alwaysSaveIntermediates", newSettings.alwaysSaveIntermediates}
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
