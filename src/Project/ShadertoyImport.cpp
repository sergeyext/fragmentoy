#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string_view>

#include <nlohmann/json.hpp>

#include "ShadertoyImport.hpp"


namespace Ftoy::Project
{
using Json = nlohmann::json;

static std::string creationDate(const Json& value)
{
    const auto text = value.is_string() ? value.get<std::string>() : value.dump();
    auto seconds = int64_t {};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seconds);
    if (error != std::errc{} || end != text.data() + text.size() || seconds <= 0 || seconds > 253402300799LL)
        return {};
    const auto date = std::chrono::year_month_day {
        std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds { std::chrono::seconds { seconds } }) };
    auto buffer = std::array<char, 11> {};
    std::snprintf(buffer.data(), buffer.size(), "%04d-%02u-%02u", static_cast<int>(date.year()),
        static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
    return buffer.data();
}

static std::string identifier(const Json& value)
{
    if (value.is_string())
        return value.get<std::string>();
    if (value.is_number_integer())
        return value.dump();
    throw std::runtime_error("Invalid Shadertoy identifier");
}

static std::optional<SourceId> passId(const std::string& type, const std::string& name)
{
    if (type == "image") return SourceId::Image;
    if (type == "common") return SourceId::Common;
    if (type == "buffer" && name.size() == 8 && name.starts_with("Buffer ") && name[7] >= 'A' && name[7] <= 'D')
        return bufferSourceId(name[7] - 'A');
    if (type == "cubemap" && name == "Cube A") return SourceId::CubeA;
    if (type == "volume" && name == "Volume A") return SourceId::VolumeA;
    if (type == "sound") return SourceId::Sound;
    return std::nullopt;
}

static ProjectPass& createPass(Project& project, const SourceId id)
{
    if (id == SourceId::Image) return project.image;
    if (id == SourceId::CubeA) return project.cubeA.emplace();
    if (id == SourceId::VolumeA) return project.volumeA.emplace();
    if (id == SourceId::Sound) return project.sound.emplace();
    return project.buffers.at(bufferIndex(id)).emplace();
}

static std::optional<bool> boolean(const Json& value)
{
    if (value.is_boolean()) return value.get<bool>();
    if (value == "true") return true;
    if (value == "false") return false;
    return std::nullopt;
}

static std::optional<int> anisotropy(const Json& value)
{
    const auto text = value.is_string() ? value.get<std::string>() : value.dump();
    auto number = int {};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size() || number < 1 || number > 16)
        return std::nullopt;
    return number;
}

static void sampler(const Json& input, ProjectChannel& channel, const std::string& context,
    std::vector<std::string>& warnings)
{
    if (!input.contains("sampler")) return;
    const auto& settings = input.at("sampler");
    if (!settings.is_object())
    {
        warnings.emplace_back(context + ": unsupported sampler");
        return;
    }
    for (const auto& [key, value] : settings.items())
    {
        if (key == "filter" && value == "point") channel.sampler.filter = ProjectSampler::Filter::Nearest;
        else if (key == "filter" && value == "linear") channel.sampler.filter = ProjectSampler::Filter::Linear;
        else if (key == "filter" && value == "mipmap") channel.sampler.filter = ProjectSampler::Filter::Mipmap;
        else if (key == "wrap" && value == "repeat") channel.sampler.repeat = true;
        else if (key == "wrap" && value == "clamp") channel.sampler.repeat = false;
        else if (key == "vflip" && boolean(value).has_value() && channel.source == ChannelSource::Texture2D)
            channel.flipY = *boolean(value);
        else if (key == "vflip" && boolean(value) == true) continue;
        else if (key == "anisotropy" && anisotropy(value).has_value() && channel.source != ChannelSource::Keyboard)
            channel.sampler.anisotropy = *anisotropy(value);
        else if (key == "anisotropy" && anisotropy(value) == 1) continue;
        else if (key == "srgb" && boolean(value) == false) continue;
        else warnings.emplace_back(context + ": unsupported sampler " + key + " = " + value.dump());
    }
}

static void convertInput(const Json& input, ProjectPass& pass, const std::string& name,
    const std::map<std::string, SourceId>& outputs, const std::span<const ShadertoyAsset> catalog,
    std::vector<std::string>& warnings, std::array<bool, 4>& occupied)
{
    const auto slot = input.at("channel").get<int>();
    if (slot < 0 || slot >= 4 || occupied.at(slot))
        throw std::runtime_error(name + ": invalid or duplicate channel");
    occupied.at(slot) = true;
    const auto context = name + " channel " + std::to_string(slot);
    auto& channel = pass.channels.at(slot);
    const auto& typeValue = input.contains("ctype") && !input.at("ctype").is_null() ?
        input.at("ctype") : input.at("type");
    const auto type = typeValue.get<std::string>();
    if (type == "keyboard") channel.source = ChannelSource::Keyboard;
    else if ((type == "texture" || type == "buffer" || type == "cubemap" || type == "volume") &&
        input.contains("id"))
    {
        const auto id = identifier(input.at("id"));
        const auto found = outputs.find(id);
        if (found != outputs.end() && (type == "buffer" || type == "texture") && bufferIndex(found->second) >= 0)
        {
            channel.source = ChannelSource::Buffer;
            channel.buffer = bufferIndex(found->second);
        }
        else if (found != outputs.end() && type == "cubemap" && found->second == SourceId::CubeA)
            channel.source = ChannelSource::CubeA;
        else if (found != outputs.end() && type == "volume" && found->second == SourceId::VolumeA)
            channel.source = ChannelSource::VolumeA;
    }
    if (channel.source == ChannelSource::None && (type == "texture" || type == "cubemap" || type == "volume"))
    {
        const auto path = input.value("filepath", input.value("src", std::string{}));
        const auto start = path.find_last_of('/');
        auto id = path.substr(start == std::string::npos ? 0 : start + 1);
        const auto dot = id.find_last_of('.');
        if (dot != std::string::npos) id.erase(dot);
        const auto kind = type == "texture" ? ChannelSource::Texture2D :
            type == "cubemap" ? ChannelSource::Cubemap : ChannelSource::Volume;
        const auto found = std::ranges::find_if(catalog, [&](const auto& asset)
        {
            return asset.id == id && asset.source == kind;
        });
        if (found != catalog.end())
        {
            channel.source = kind;
            channel.assetId = found->id;
        }
    }
    if (channel.source == ChannelSource::None)
    {
        warnings.emplace_back(context + ": unsupported or unresolved input " + type);
        return;
    }
    sampler(input, channel, context, warnings);
}

ShadertoyImport importShadertoy(const std::string_view json, const std::span<const ShadertoyAsset> catalog)
{
    const auto document = Json::parse(json);
    const auto& root = document.contains("Shader") ? document.at("Shader") : document;
    const auto& passes = root.at("renderpass");
    if (!passes.is_array()) throw std::runtime_error("Shadertoy renderpass must be an array");
    ShadertoyImport result;
    if (root.contains("info"))
    {
        const auto& info = root.at("info");
        result.project.metadata.title = info.value("name", std::string{});
        result.project.metadata.author = info.value("username", std::string{});
        result.project.metadata.description = info.value("description", std::string{});
        if (const auto date = info.find("date"); date != info.end() && !date->is_null())
        {
            result.project.metadata.createdDate = creationDate(*date);
            if (result.project.metadata.createdDate.empty())
                result.warnings.emplace_back("info.date: unsupported creation date");
        }
    }
    std::map<std::string, SourceId> outputs;
    std::array<bool, sourceCount> seen {};
    for (const auto& pass : passes)
    {
        const auto name = pass.at("name").get<std::string>();
        const auto id = passId(pass.at("type").get<std::string>(), name);
        if (!id)
        {
            result.warnings.emplace_back(name + ": unsupported pass");
            continue;
        }
        if (seen.at(sourceIndex(*id))) throw std::runtime_error(name + ": duplicate pass");
        seen.at(sourceIndex(*id)) = true;
        const auto code = pass.at("code").get<std::string>();
        if (*id == SourceId::Common) result.project.common = code;
        else createPass(result.project, *id).source = code;
        for (const auto& output : pass.value("outputs", Json::array()))
            if (!outputs.emplace(identifier(output.at("id")), *id).second)
                throw std::runtime_error(name + ": duplicate output ID");
    }
    if (!seen.at(sourceIndex(SourceId::Image))) throw std::runtime_error("Shadertoy project has no Image pass");
    for (const auto& pass : passes)
    {
        const auto name = pass.at("name").get<std::string>();
        const auto id = passId(pass.at("type").get<std::string>(), name);
        if (!id || *id == SourceId::Common) continue;
        auto* target = result.project.getPass(*id);
        if (target == nullptr) throw std::runtime_error(name + ": missing pass");
        std::array<bool, 4> occupied {};
        for (const auto& input : pass.value("inputs", Json::array()))
            convertInput(input, *target, name, outputs, catalog, result.warnings, occupied);
    }
    return result;
}
}
