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

struct VideoAlias { std::string_view stem, id; };
// The editor reported MP4 paths for these videos; the bundled copies are Ogg.
static constexpr std::array videoAliases {
    VideoAlias {"3405e48f74815c7baa49133bdc835142948381fbe003ad2f12f5087715731153", "4df3zn"},
    VideoAlias {"c3a071ecf273428bc72fc72b2dd972671de8da420a2d4f917b75d20e1c24b34c", "4sX3Rn"},
};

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
        else if (key == "vflip" && boolean(value).has_value() &&
            (channel.source == ChannelSource::Texture2D || channel.source == ChannelSource::Video))
            channel.flipY = *boolean(value);
        else if (key == "vflip" && channel.source == ChannelSource::Cubemap && boolean(value) == false) continue;
        else if (key == "vflip" && boolean(value) == true) continue;
        else if (key == "anisotropy" && anisotropy(value).has_value() && channel.source != ChannelSource::Keyboard)
            channel.sampler.anisotropy = *anisotropy(value);
        else if (key == "anisotropy" && anisotropy(value) == 1) continue;
        else if (key == "srgb" && boolean(value) == false) continue;
        else if (key == "internal" && value == "byte") continue;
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
    if (channel.source == ChannelSource::None && (type == "texture" || type == "cubemap" || type == "volume" || type == "video"))
    {
        const auto path = input.value("filepath", input.value("src", std::string{}));
        if (type == "video" && (!path.starts_with("/media/a/") ||
            !(path.ends_with(".webm") || path.ends_with(".ogv") || path.ends_with(".mp4")) || path.find('/', 9) != std::string::npos))
        {
            warnings.emplace_back(context + ": unsupported or unresolved video path " + path);
            return;
        }
        const auto start = path.find_last_of('/');
        auto id = path.substr(start == std::string::npos ? 0 : start + 1);
        const auto dot = id.find_last_of('.');
        if (dot != std::string::npos) id.erase(dot);
        const auto kind = type == "video" ? ChannelSource::Video : type == "texture" ? ChannelSource::Texture2D :
            type == "cubemap" ? ChannelSource::Cubemap : ChannelSource::Volume;
        const auto found = std::ranges::find_if(catalog, [&](const auto& asset)
        {
            const bool observedAlias = kind == ChannelSource::Video && path.ends_with(".mp4") &&
                asset.extension == ".ogv" && input.contains("id") && input.at("id").is_string() &&
                std::ranges::any_of(videoAliases, [&](const auto& alias)
                { return alias.stem == id && input.at("id").get<std::string>() == alias.id; });
            return asset.id == id && asset.source == kind &&
                (kind != ChannelSource::Video || (!asset.extension.empty() && path.ends_with(asset.extension)) || observedAlias);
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
        if (const auto date = info.find("date"); date != info.end() && !date->is_null() && *date != "")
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

ShadertoyExport exportShadertoy(const Project& project, const std::span<const ShadertoyAsset> catalog)
{
    // IDs and filepaths are from serialized Shadertoy projects, not local filenames.
    // https://github.com/webaverse/assets/blob/master/shaders.json
    // https://huggingface.co/datasets/3dcodeverse/3dcodeverse-2m/commit/1f7da8728630ef12c4fcbd26a95d06d35d50fa91
    // Additional source metadata: https://huggingface.co/datasets/ilabai/3dcodeverse/commit/06e196f529c910155dd13b308d8e26a79dc747bb
    // https://huggingface.co/datasets/3dcodeverse/3dcodeverse-2m/commit/b42abaa8b23d660ff1ff4dea153648ff3f79e17f
    // https://huggingface.co/datasets/ilabai/3dcodeverse/commit/c67d4eedd683e2eadeb3904f29e8b1c5bf3c7b1f
    // https://huggingface.co/datasets/ilabai/3dcodeverse/commit/655cf53aa59c0934fda659e789ed642ad2b4c615
    // https://huggingface.co/datasets/ilabai/3dcodeverse/blame/2d4423f1513a952c4f2fb1d393a293b32b991e35/shadertoy/X3/X32fDm/meta.json
    struct Media { std::string_view stem, id, extension; ChannelSource kind; };
    // Media IDs and paths were captured from the Shadertoy editor serializer.
    static constexpr std::array media {
        // Archived editor input records:
        // https://huggingface.co/datasets/ilabai/3dcodeverse/blob/2e9b5e0de466320377d9e78fbffc838a473eb861/shadertoy/tf/tf2BzR/shader.json
        // https://huggingface.co/datasets/ilabai/3dcodeverse/blob/304b69d8580309ee9f0fd3736409d9057b00e75c/shadertoy/tf/tf2BWt/shader.json
        // https://huggingface.co/datasets/ilabai/3dcodeverse/blob/2e9b5e0de466320377d9e78fbffc838a473eb861/shadertoy/Xc/Xc33zr/shader.json
        Media { "35c87bcb8d7af24c54d41122dadb619dd920646a0bd0e477e7bdc6d12876df17", "XdfGRr", ".webm", ChannelSource::Video },
        Media { "e81e818ac76a8983d746784b423178ee9f6cdcdf7f8e8d719341a6fe2d2ab303", "Xdf3Rn", ".webm", ChannelSource::Video },
        Media { videoAliases[0].stem, videoAliases[0].id, ".mp4", ChannelSource::Video },
        Media { videoAliases[1].stem, videoAliases[1].id, ".mp4", ChannelSource::Video },
        Media { "488bd40303a2e2b9a71987e48c66ef41f5e937174bf316d3ed0e86410784b919", "XdX3zn", ".jpg", ChannelSource::Cubemap },
        Media { "550a8cce1bf403869fde66dddf6028dd171f1852f4a704a465e1b80d23955663", "4dX3zn", ".png", ChannelSource::Cubemap },
        Media { "585f9546c092f53ded45332b343144396c0b2d70d9965f585ebc172080d8aa58", "XsfGzn", ".jpg", ChannelSource::Cubemap },
        Media { "793a105653fbdadabdc1325ca08675e1ce48ae5f12e37973829c87bea4be3232", "4sfGzn", ".png", ChannelSource::Cubemap },
        Media { "cb49c003b454385aa9975733aff4571c62182ccdda480aaba9a8d250014f00ec", "XsBSR3", ".png", ChannelSource::Texture2D },
        Media { "08b42b43ae9d3c0605da11d0eac86618ea888e62cdd9518ee8b9097488b31560", "4dXGzr", ".png", ChannelSource::Texture2D },
        Media { "0c7bf5fe9462d5bffbd11126e82908e39be3ce56220d900f633d58fb432e56f5", "4dXGzn", ".png", ChannelSource::Texture2D },
        Media { "0a40562379b63dfb89227e6d172f39fdce9022cba76623f1054a2c83d6c0ba5d", "4sf3Rn", ".png", ChannelSource::Texture2D },
        Media { "fb918796edc3d2221218db0811e240e72e340350008338b0c07a52bd353666a6", "4sfGRn", ".jpg", ChannelSource::Texture2D },
        Media { "8de3a3924cb95bd0e95a443fff0326c869f9d4979cd1d5b6e94e2a01f5be53e9", "4dfGRn", ".jpg", ChannelSource::Texture2D },
        Media { "cbcbb5a6cfb55c36f8f021fbb0e3f69ac96339a39fa85cd96f2017a2192821b5", "Xsf3Rn", ".png", ChannelSource::Texture2D },
        Media { "cd4c518bc6ef165c39d4405b347b51ba40f8d7a065ab0e8d2e4f422cbc1e8a43", "XsXGRn", ".jpg", ChannelSource::Texture2D },
        Media { "92d7758c402f0927011ca8d0a7e40251439fba3a1dac26f5b8b62026323501aa", "XsX3Rn", ".jpg", ChannelSource::Texture2D },
        Media { "79520a3d3a0f4d3caa440802ef4362e99d54e12b1392973e4ea321840970a88a", "Xsf3Rr", ".jpg", ChannelSource::Texture2D },
        Media { "3871e838723dd6b166e490664eead8ec60aedd6b8d95bc8e2fe3f882f0fd90f0", "4df3Rr", ".jpg", ChannelSource::Texture2D },
        Media { "ad56fba948dfba9ae698198c109e71f118a54d209c0ea50d77ea546abad89c57", "4sf3Rr", ".png", ChannelSource::Texture2D },
        Media { "3083c722c0c738cad0f468383167a0d246f91af2bfa373e9c5c094fb8c8413e0", "XdXGzn", ".png", ChannelSource::Texture2D },
        Media { "10eb4fe0ac8a7dc348a2cc282ca5df1759ab8bf680117e4047728100969e7b43", "4dXGRn", ".jpg", ChannelSource::Texture2D },
        Media { "95b90082f799f48677b4f206d856ad572f1d178c676269eac6347631d4447258", "4sXGRn", ".jpg", ChannelSource::Texture2D },
        Media { "f735bee5b64ef98879dc618b016ecf7939a5756040c2cde21ccb15e69a6e1cfb", "Xsf3zn", ".png", ChannelSource::Texture2D },
        Media { "52d2a8f514c4fd2d9866587f4d7b2a5bfa1a11a0e772077d7682deb8b3b517e5", "XdX3Rn", ".jpg", ChannelSource::Texture2D },
        Media { "bd6464771e47eed832c5eb2cd85cdc0bfc697786b903bfd30f890f9d4fc36657", "4dX3Rn", ".jpg", ChannelSource::Texture2D },
        Media { "8979352a182bde7c3c651ba2b2f4e0615de819585cc37b7175bcefbca15a6683", "XdXGzr", ".jpg", ChannelSource::Texture2D },
        Media { "85a6d68622b36995ccb98a89bbb119edf167c914660e4450d313de049320005c", "Xdf3zn", ".png", ChannelSource::Texture2D },
        Media { "e6e5631ce1237ae4c05b3563eda686400a401df4548d0f9fad40ecac1659c46c", "XdfGRn", ".jpg", ChannelSource::Texture2D },
        Media { "1f7dca9c22f324751f2a5a59c9b181dfe3b5564a04b724c657732d0bf09c99db", "XsfGRn", ".jpg", ChannelSource::Texture2D },
        Media { "94284d43be78f00eb6b298e6d78656a1b34e2b91b34940d02f1ca8b22310e8a0", "XsX3zn", ".png", ChannelSource::Cubemap },
        Media { "0681c014f6c88c356cf9c0394ffe015acc94ec1474924855f45d22c3e70b5785", "4sX3zn", ".png", ChannelSource::Cubemap },
        Media { "27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04", "4sfGRr", ".bin", ChannelSource::Volume },
        Media { "aea6b99da1d53055107966b59ac5444fc8bc7b3ce2d0bbb6a4a3cbae1d97f3aa", "XdX3Rr", ".bin", ChannelSource::Volume },
    };
    static constexpr std::array bufferIds { "4dXGR8", "XsXGR8", "4sXGR8", "XdfGR8" };
    ShadertoyExport result;
    Json root = { { "ver", "0.1" }, { "info", { { "name", project.metadata.title },
        { "username", project.metadata.author }, { "description", project.metadata.description } } },
        { "renderpass", Json::array() } };
    if (!project.metadata.createdDate.empty())
    {
        auto year = int {};
        auto month = unsigned {};
        auto day = unsigned {};
        char tail = 0;
        if (std::sscanf(project.metadata.createdDate.c_str(), "%d-%u-%u%c", &year, &month, &day, &tail) == 3)
        {
            const auto date = std::chrono::year { year } / std::chrono::month { month } / std::chrono::day { day };
            if (date.ok())
                root["info"]["date"] = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::sys_days { date }.time_since_epoch()).count());
            else result.warnings.emplace_back("info.date: unsupported creation date");
        }
        else result.warnings.emplace_back("info.date: unsupported creation date");
    }
    const auto addPass = [&](const std::string& name, const std::string& type, const std::string& code,
        const ProjectPass* pass, const std::string& output)
    {
        Json item = { { "name", name }, { "type", type }, { "description", "" }, { "code", code },
            { "inputs", Json::array() }, { "outputs", Json::array() } };
        if (!output.empty()) item["outputs"].push_back({ { "id", output }, { "channel", 0 } });
        if (pass)
        {
            for (std::size_t slot = 0; slot < pass->channels.size(); ++slot)
            {
                const auto& channel = pass->channels[slot];
                if (channel.source == ChannelSource::None) continue;
                const auto context = name + " channel " + std::to_string(slot);
                auto id = std::string {}, path = std::string {}, kind = std::string {};
                if (channel.source == ChannelSource::Buffer && channel.buffer >= 0 && channel.buffer < 4 &&
                    project.buffers.at(channel.buffer))
                {
                    id = bufferIds.at(channel.buffer);
                    path = "/media/previz/buffer0" + std::to_string(channel.buffer) + ".png";
                    kind = "texture";
                }
                else if (channel.source == ChannelSource::CubeA && project.cubeA)
                {
                    id = "4dX3Rr"; path = "/media/a//media/previz/cubemap00.png"; kind = "cubemap";
                }
                else if (channel.source == ChannelSource::Keyboard)
                {
                    id = "4dXGRr"; path = "/presets/tex00.jpg"; kind = "keyboard";
                }
                else if (channel.source == ChannelSource::Texture2D || channel.source == ChannelSource::Cubemap ||
                    channel.source == ChannelSource::Volume || channel.source == ChannelSource::Video)
                {
                    const auto found = std::ranges::find_if(media, [&](const auto& entry)
                    { return entry.stem == channel.assetId && entry.kind == channel.source; });
                    const auto known = std::ranges::find_if(catalog, [&](const auto& asset)
                    {
                        if (asset.id != channel.assetId || asset.source != channel.source) return false;
                        if (channel.source != ChannelSource::Video) return true;
                        if (found == media.end()) return false;
                        return asset.extension == found->extension ||
                            (asset.extension == ".ogv" && found->extension == ".mp4" &&
                                std::ranges::any_of(videoAliases, [&](const auto& alias)
                                { return alias.stem == found->stem && alias.id == found->id; }));
                    });
                    if (found != media.end() && known != catalog.end())
                    {
                        id = found->id; path = "/media/a/" + std::string(found->stem) + std::string(found->extension);
                        kind = channel.source == ChannelSource::Video ? "video" : channel.source == ChannelSource::Cubemap ? "cubemap" :
                            channel.source == ChannelSource::Volume ? "volume" : "texture";
                    }
                }
                if (id.empty())
                {
                    result.warnings.emplace_back(context + ": unsupported or unresolved input" +
                        (channel.source == ChannelSource::Video && !channel.assetId.empty() ? " video " + channel.assetId : ""));
                    continue;
                }
                const auto filter = channel.source == ChannelSource::Keyboard ? "linear" :
                    channel.sampler.filter == ProjectSampler::Filter::Nearest ? "point" :
                    channel.sampler.filter == ProjectSampler::Filter::Mipmap ? "mipmap" : "linear";
                const auto wrap = channel.source == ChannelSource::Keyboard || channel.source == ChannelSource::CubeA ||
                    channel.source == ChannelSource::Cubemap ?
                    "clamp" : channel.sampler.repeat ? "repeat" : "clamp";
                const auto flip = channel.source == ChannelSource::Texture2D || channel.source == ChannelSource::Video ? channel.flipY :
                    channel.source != ChannelSource::Cubemap;
                Json sampler = { { "filter", filter }, { "wrap", wrap }, { "vflip", flip ? "true" : "false" },
                    { "srgb", "false" }, { "internal", "byte" },
                    { "anisotropy", channel.source == ChannelSource::Keyboard ? 1 : channel.sampler.anisotropy } };
                auto previewPath = path;
                if (path.starts_with("/media/a/")) previewPath.replace(0, 9, "/media/ap/");
                item["inputs"].push_back({ { "id", id }, { "filepath", path }, { "previewfilepath", previewPath },
                    { "type", kind }, { "channel", slot }, { "sampler", sampler }, { "published", 1 } });
            }
        }
        root["renderpass"].push_back(std::move(item));
    };
    addPass("Image", "image", project.image.source, &project.image, "4dfGRr");
    if (project.common) addPass("Common", "common", *project.common, nullptr, "");
    for (int index = 0; index < 4; ++index)
        if (project.buffers[index])
            addPass("Buffer " + std::string(1, static_cast<char>('A' + index)), "buffer",
                project.buffers[index]->source, &*project.buffers[index], bufferIds[index]);
    if (project.cubeA) addPass("Cube A", "cubemap", project.cubeA->source, &*project.cubeA, "4dX3Rr");
    if (project.volumeA) addPass("Volume A", "volume", project.volumeA->source, &*project.volumeA, "XsX3Rr");
    // https://huggingface.co/datasets/ilabai/3dcodeverse/blob/f2a70b27e4b06fca0ae88260c1410047ae3d68bd/shadertoy/4f/4f2SzG/meta.json
    if (project.sound) addPass("Sound", "sound", project.sound->source, &*project.sound, "");
    result.json = root.dump();
    return result;
}
}
