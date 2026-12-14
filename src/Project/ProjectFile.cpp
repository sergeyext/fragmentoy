#include <algorithm>
#include <chrono>
#include <fstream>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "AtomicFile.hpp"
#include "ProjectPaths.hpp"

#include "ProjectFile.hpp"


namespace Ftoy::Project
{
using Json = nlohmann::json;

[[noreturn]] static void invalid(const std::string& where, const std::string& message)
{
    throw std::runtime_error(where + ": " + message);
}

static void objectKeys(const Json& value, const std::string& where, std::initializer_list<std::string_view> allowed)
{
    if (!value.is_object())
        invalid(where, "expected object");
    for (auto it = value.begin(); it != value.end(); ++it)
    {
        if (std::ranges::find(allowed, it.key()) == allowed.end())
            invalid(where + "." + it.key(), "unsupported field");
    }
}

static const Json& required(const Json& value, const char* key, const std::string& where)
{
    auto it = value.find(key);
    if (it == value.end())
        invalid(where + "." + key, "missing field");
    return *it;
}

static std::string stringValue(const Json& value, const std::string& where)
{
    if (!value.is_string())
        invalid(where, "expected string");
    return value.get<std::string>();
}

static void validateMetadata(const ProjectMetadata& metadata)
{
    const auto validateText = [](const std::string& value, const std::string& where)
    {
        if (value.find('\0') != std::string::npos)
            invalid(where, "NUL is not supported");
    };
    const auto validateSingleLine = [](const std::string& value, const std::string& where)
    {
        if (value.find_first_of("\r\n") != std::string::npos || value.find("\xC2\x85") != std::string::npos ||
            value.find("\xE2\x80\xA8") != std::string::npos || value.find("\xE2\x80\xA9") != std::string::npos)
            invalid(where, "expected a single line");
    };
    validateText(metadata.title, "$.metadata.title");
    validateText(metadata.author, "$.metadata.author");
    validateText(metadata.description, "$.metadata.description");
    validateSingleLine(metadata.title, "$.metadata.title");
    validateSingleLine(metadata.author, "$.metadata.author");
    const auto& date = metadata.createdDate;
    if (date.empty())
        return;
    if (date.size() != 10 || date[4] != '-' || date[7] != '-')
        invalid("$.metadata.createdDate", "expected an ISO date YYYY-MM-DD");
    for (std::size_t i = 0; i < date.size(); ++i)
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9'))
            invalid("$.metadata.createdDate", "expected an ISO date YYYY-MM-DD");
    const int year = (date[0] - '0') * 1000 + (date[1] - '0') * 100 + (date[2] - '0') * 10 + date[3] - '0';
    const auto month = static_cast<uint32_t>((date[5] - '0') * 10 + date[6] - '0');
    const auto day = static_cast<uint32_t>((date[8] - '0') * 10 + date[9] - '0');
    if (!std::chrono::year_month_day {
            std::chrono::year { year }, std::chrono::month { month }, std::chrono::day { day } }
             .ok())
        invalid("$.metadata.createdDate", "expected a valid calendar date");
}

static ProjectMetadata readMetadata(const Json& value)
{
    objectKeys(value, "$.metadata", { "title", "author", "description", "createdDate" });
    ProjectMetadata metadata;
    if (const auto it = value.find("title"); it != value.end())
        metadata.title = stringValue(*it, "$.metadata.title");
    if (const auto it = value.find("author"); it != value.end())
        metadata.author = stringValue(*it, "$.metadata.author");
    if (const auto it = value.find("description"); it != value.end())
        metadata.description = stringValue(*it, "$.metadata.description");
    if (const auto it = value.find("createdDate"); it != value.end())
        metadata.createdDate = stringValue(*it, "$.metadata.createdDate");
    validateMetadata(metadata);
    return metadata;
}

static void validateIdentifier(const std::string& value, const std::string& where)
{
    if (value.empty() || value.find('\0') != std::string::npos)
        invalid(where, "expected a non-empty string without NUL");
}

static void validatePath(const std::string& value, const std::string& where)
{
    validateIdentifier(value, where);
    if (value.front() == '/' || value.find('\\') != std::string::npos || (value.size() >= 2 && value[1] == ':'))
        invalid(where, "expected a relative path using forward slashes");
}

static ProjectSampler readSampler(const Json& channel, const std::string& where)
{
    ProjectSampler sampler;
    const auto it = channel.find("sampler");
    if (it == channel.end())
        return sampler;
    objectKeys(*it, where + ".sampler", { "filter", "wrap", "flipY", "anisotropy" });
    if (const auto field = it->find("filter"); field != it->end())
    {
        const auto filter = stringValue(*field, where + ".sampler.filter");
        if (filter == "nearest")
            sampler.filter = ProjectSampler::Filter::Nearest;
        else if (filter == "linear")
            sampler.filter = ProjectSampler::Filter::Linear;
        else if (filter == "mipmap")
            sampler.filter = ProjectSampler::Filter::Mipmap;
        else
            invalid(where + ".sampler.filter", "unsupported filter " + filter);
    }
    if (const auto field = it->find("wrap"); field != it->end())
    {
        const auto wrap = stringValue(*field, where + ".sampler.wrap");
        if (wrap == "repeat")
            sampler.repeat = true;
        else if (wrap == "clamp")
            sampler.repeat = false;
        else
            invalid(where + ".sampler.wrap", "unsupported wrap " + wrap);
    }
    if (const auto field = it->find("anisotropy"); field != it->end())
    {
        if (!field->is_number_integer() || *field < 1 || *field > 16)
            invalid(where + ".sampler.anisotropy", "expected integer from 1 to 16");
        sampler.anisotropy = field->get<int>();
    }
    return sampler;
}

static ProjectChannel readChannel(const Json& value, const std::string& where, std::vector<std::string>& warnings)
{
    ProjectChannel channel;
    if (value.is_null())
        return channel;
    objectKeys(value, where, { "type", "sampler", "asset", "buffer", "flipY" });
    const auto type = stringValue(required(value, "type", where), where + ".type");
    if (type == "none")
        channel.source = ChannelSource::None;
    else if (type == "texture2d")
        channel.source = ChannelSource::Texture2D;
    else if (type == "cubemap")
        channel.source = ChannelSource::Cubemap;
    else if (type == "buffer")
        channel.source = ChannelSource::Buffer;
    else if (type == "keyboard")
        channel.source = ChannelSource::Keyboard;
    else if (type == "volume")
        channel.source = ChannelSource::Volume;
    else if (type == "cubeA")
        channel.source = ChannelSource::CubeA;
    else if (type == "volumeA")
        channel.source = ChannelSource::VolumeA;
    else if (type == "video")
        channel.source = ChannelSource::Video;
    else
        invalid(where + ".type", "unsupported channel type " + type);

    channel.sampler = readSampler(value, where);
    const auto orientation = value.find("flipY");
    const auto sampler = value.find("sampler");
    const auto legacy = sampler == value.end() ? Json::const_iterator {} : sampler->find("flipY");
    const bool hasLegacy = sampler != value.end() && legacy != sampler->end();
    if (orientation != value.end() && !orientation->is_boolean())
        invalid(where + ".flipY", "expected boolean");
    if (hasLegacy && !legacy->is_boolean())
        invalid(where + ".sampler.flipY", "expected boolean");
    if (orientation != value.end() && hasLegacy && *orientation != *legacy)
        invalid(where + ".flipY", "conflicts with sampler.flipY");
    if (orientation != value.end())
        channel.flipY = orientation->get<bool>();
    else if (hasLegacy)
        channel.flipY = legacy->get<bool>();
    const bool assetType = channel.source == ChannelSource::Texture2D || channel.source == ChannelSource::Cubemap ||
                           channel.source == ChannelSource::Volume || channel.source == ChannelSource::Video;
    if (assetType)
    {
        const auto& asset = required(value, "asset", where);
        objectKeys(asset, where + ".asset", { "id", "path" });
        if (asset.size() != 1)
            invalid(where + ".asset", "expected exactly one of id or path");
        if (const auto it = asset.find("id"); it != asset.end())
        {
            channel.assetId = stringValue(*it, where + ".asset.id");
            validateIdentifier(channel.assetId, where + ".asset.id");
        }
        else
        {
            channel.assetPath = stringValue(required(asset, "path", where + ".asset"), where + ".asset.path");
            validatePath(channel.assetPath, where + ".asset.path");
        }
    }
    else if (value.contains("asset"))
    {
        invalid(where + ".asset", "not applicable to " + type);
    }
    if (channel.source == ChannelSource::Buffer)
    {
        const auto buffer = stringValue(required(value, "buffer", where), where + ".buffer");
        if (buffer.size() != 1 || buffer[0] < 'A' || buffer[0] > 'D')
            invalid(where + ".buffer", "expected A, B, C, or D");
        channel.buffer = buffer[0] - 'A';
    }
    else if (value.contains("buffer"))
    {
        invalid(where + ".buffer", "not applicable to " + type);
    }
    if (!channel.flipY &&
        (channel.source == ChannelSource::Cubemap || channel.source == ChannelSource::CubeA ||
         channel.source == ChannelSource::Buffer ||
         channel.source == ChannelSource::Keyboard || channel.source == ChannelSource::Volume ||
         channel.source == ChannelSource::VolumeA))
        warnings.push_back(where + ": flipY is not supported for " + type + " channels");
    return channel;
}

static ProjectPass readPass(const Json& value, const std::string& where, std::vector<std::string>& warnings)
{
    objectKeys(value, where, { "source", "channels" });
    ProjectPass pass;
    pass.source = stringValue(required(value, "source", where), where + ".source");
    const auto& channels = required(value, "channels", where);
    if (!channels.is_array() || channels.size() != pass.channels.size())
        invalid(where + ".channels", "expected exactly four channels");
    for (std::size_t i = 0; i < pass.channels.size(); ++i)
        pass.channels[i] = readChannel(channels[i], where + ".channels[" + std::to_string(i) + "]", warnings);
    return pass;
}

static Project readProject(const Json& root, std::vector<std::string>& warnings)
{
    const std::string rootLocation = "$";
    objectKeys(root, rootLocation, { "format", "version", "passes", "metadata" });
    if (stringValue(required(root, "format", rootLocation), "$.format") != "fragmentoy")
        invalid("$.format", "unsupported project format");
    const auto& version = required(root, "version", rootLocation);
    if (!version.is_number_integer() || (version != 1 && version != 2))
        invalid("$.version", "unsupported project version");
    if (version == 1 && root.contains("metadata"))
        invalid("$.metadata", "unsupported field in project version 1");
    const auto& passes = required(root, "passes", rootLocation);
    objectKeys(passes, "$.passes",
        { "image", "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "sound", "volumeA" });
    Project project;
    if (const auto it = root.find("metadata"); it != root.end())
        project.metadata = readMetadata(*it);
    project.image = readPass(required(passes, "image", "$.passes"), "$.passes.image", warnings);
    if (const auto it = passes.find("common"); it != passes.end())
    {
        objectKeys(*it, "$.passes.common", { "source" });
        project.common = stringValue(required(*it, "source", "$.passes.common"), "$.passes.common.source");
    }
    for (int i = 0; i < 4; ++i)
    {
        const auto name = std::string("buffer") + static_cast<char>('A' + i);
        if (const auto it = passes.find(name); it != passes.end())
            project.buffers[i] = readPass(*it, "$.passes." + name, warnings);
    }
    if (const auto it = passes.find("cubeA"); it != passes.end())
        project.cubeA = readPass(*it, "$.passes.cubeA", warnings);
    if (const auto it = passes.find("volumeA"); it != passes.end())
        project.volumeA = readPass(*it, "$.passes.volumeA", warnings);
    if (const auto it = passes.find("sound"); it != passes.end())
        project.sound = readPass(*it, "$.passes.sound", warnings);
    const auto validateReferences = [&project](const ProjectPass& pass, const std::string& name)
    {
        for (std::size_t i = 0; i < pass.channels.size(); ++i)
        {
            const auto& channel = pass.channels[i];
            if (channel.source == ChannelSource::Buffer && !project.buffers[channel.buffer])
                invalid("$.passes." + name + ".channels[" + std::to_string(i) + "].buffer",
                        "referenced buffer is not enabled");
            if (channel.source == ChannelSource::CubeA && !project.cubeA)
                invalid("$.passes." + name + ".channels[" + std::to_string(i) + "].type",
                        "referenced Cube A is not enabled");
            if (channel.source == ChannelSource::VolumeA && !project.volumeA)
                invalid("$.passes." + name + ".channels[" + std::to_string(i) + "].type",
                        "referenced Volume A is not enabled");
        }
    };
    validateReferences(project.image, "image");
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i])
            validateReferences(*project.buffers[i], std::string("buffer") + static_cast<char>('A' + i));
    if (project.cubeA)
        validateReferences(*project.cubeA, "cubeA");
    if (project.volumeA)
        validateReferences(*project.volumeA, "volumeA");
    if (project.sound)
        validateReferences(*project.sound, "sound");
    return project;
}

static Json writeChannel(const ProjectChannel& channel)
{
    if (channel.source == ChannelSource::None && channel.sampler == ProjectSampler {} && channel.assetId.empty() &&
        channel.assetPath.empty() && channel.buffer == -1 && channel.flipY)
        return nullptr;
    std::string type;
    switch (channel.source)
    {
    case ChannelSource::None:
        type = "none";
        break;
    case ChannelSource::Texture2D:
        type = "texture2d";
        break;
    case ChannelSource::Cubemap:
        type = "cubemap";
        break;
    case ChannelSource::Buffer:
        type = "buffer";
        break;
    case ChannelSource::Keyboard:
        type = "keyboard";
        break;
    case ChannelSource::Volume:
        type = "volume";
        break;
    case ChannelSource::CubeA:
        type = "cubeA";
        break;
    case ChannelSource::VolumeA:
        type = "volumeA";
        break;
    case ChannelSource::Video:
        type = "video";
        break;
    default:
        throw std::runtime_error("Invalid project channel type");
    }
    std::string filter;
    switch (channel.sampler.filter)
    {
    case ProjectSampler::Filter::Nearest:
        filter = "nearest";
        break;
    case ProjectSampler::Filter::Linear:
        filter = "linear";
        break;
    case ProjectSampler::Filter::Mipmap:
        filter = "mipmap";
        break;
    default:
        throw std::runtime_error("Invalid project sampler filter");
    }
    if (channel.sampler.anisotropy < 1 || channel.sampler.anisotropy > 16)
        throw std::runtime_error("Invalid project sampler anisotropy");
    Json result = { { "type", type },
                    { "flipY", channel.flipY },
                    { "sampler",
                      { { "filter", filter },
                        { "wrap", channel.sampler.repeat ? "repeat" : "clamp" },
                        { "anisotropy", channel.sampler.anisotropy } } } };
    if (!channel.assetId.empty() || !channel.assetPath.empty())
    {
        result["asset"] = Json::object();
        if (!channel.assetId.empty())
            result["asset"]["id"] = channel.assetId;
        if (!channel.assetPath.empty())
            result["asset"]["path"] = channel.assetPath;
    }
    if (channel.buffer != -1)
    {
        if (channel.buffer < 0 || channel.buffer > 3)
            throw std::runtime_error("Invalid project buffer index");
        result["buffer"] = std::string(1, static_cast<char>('A' + channel.buffer));
    }
    return result;
}

static Json writePass(const ProjectPass& pass)
{
    Json channels = Json::array();
    for (const auto& channel : pass.channels)
        channels.push_back(writeChannel(channel));
    return { { "source", pass.source }, { "channels", std::move(channels) } };
}

static Json writeProject(const Project& project)
{
    Json passes = { { "image", writePass(project.image) } };
    if (project.common)
        passes["common"] = { { "source", *project.common } };
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i])
            passes[std::string("buffer") + static_cast<char>('A' + i)] = writePass(*project.buffers[i]);
    if (project.cubeA)
        passes["cubeA"] = writePass(*project.cubeA);
    if (project.volumeA)
        passes["volumeA"] = writePass(*project.volumeA);
    if (project.sound)
        passes["sound"] = writePass(*project.sound);
    Json root = { { "format", "fragmentoy" }, { "version", 2 }, { "passes", std::move(passes) } };
    const auto& metadata = project.metadata;
    if (!(metadata == ProjectMetadata {}))
    {
        Json values = Json::object();
        if (!metadata.title.empty())
            values["title"] = metadata.title;
        values["author"] = metadata.author;
        if (!metadata.description.empty())
            values["description"] = metadata.description;
        if (!metadata.createdDate.empty())
            values["createdDate"] = metadata.createdDate;
        root["metadata"] = std::move(values);
    }
    return root;
}


Project loadProject(const std::filesystem::path& path, std::vector<std::string>& warnings,
    std::vector<FileRevision>* revisions)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open project file: " + pathUtf8(path));
    try
    {
        std::vector<std::string> newWarnings;
        std::map<int, std::set<std::string>> keys;
        const auto manifest = std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (file.bad())
            throw std::runtime_error("Cannot read project file: " + pathUtf8(path));
        auto loadedRevisions = std::vector<FileRevision> {{path, manifest}};
        Json root = Json::parse(
            manifest,
            [&keys](const int depth, const Json::parse_event_t event, const Json& value)
            {
                if (event == Json::parse_event_t::object_start)
                    keys[depth].clear();
                else if (event == Json::parse_event_t::key && !keys[depth - 1].insert(value.get<std::string>()).second)
                    throw std::runtime_error("Invalid project JSON: duplicate key " + value.get<std::string>());
                else if (event == Json::parse_event_t::object_end)
                    keys.erase(depth);
                return true;
            });
        if (file.bad())
            throw std::runtime_error("Cannot read project file: " + pathUtf8(path));
        if (!root.contains("version") || root["version"] != 3)
            invalid("$.version", "unsupported project version");
        if (!root.contains("passes") || !root["passes"].is_object())
            invalid("$.passes", "expected object");
        auto sourceFiles = Project {}.sourceFiles;
        std::set<std::filesystem::path> usedPaths;
        for (std::size_t i = 0; i < sourceCount; ++i)
        {
            const auto id = static_cast<SourceId>(i);
            auto it = root["passes"].find(sourceName(id));
            if (it == root["passes"].end())
                continue;
            const auto where = std::string("$.passes.") + sourceName(id);
            if (!it->is_object() || it->contains("source"))
                invalid(where, "expected sourceFile");
            const auto sourceFile = stringValue(required(*it, "sourceFile", where), where + ".sourceFile");
            validatePath(sourceFile, where + ".sourceFile");
            const auto sourcePath = (path.parent_path() / utf8Path(sourceFile)).lexically_normal();
            if (!usedPaths.insert(std::filesystem::absolute(sourcePath)).second ||
                std::filesystem::absolute(sourcePath) == std::filesystem::absolute(path).lexically_normal())
                invalid(where + ".sourceFile", "source paths must be distinct from each other and the project file");
            std::ifstream source(sourcePath, std::ios::binary);
            if (!source)
                throw std::runtime_error("Cannot open shader source: " + pathUtf8(sourcePath));
            std::string contents((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
            if (source.bad())
                throw std::runtime_error("Cannot read shader source: " + pathUtf8(sourcePath));
            loadedRevisions.push_back({sourcePath, contents});
            sourceFiles[sourceIndex(id)] = sourceFile;
            it->erase("sourceFile");
            (*it)["source"] = std::move(contents);
        }
        root["version"] = 2;
        auto project = readProject(root, newWarnings);
        project.sourceFiles = std::move(sourceFiles);
        warnings.insert(warnings.end(), newWarnings.begin(), newWarnings.end());
        if (revisions != nullptr)
            *revisions = std::move(loadedRevisions);
        return project;
    }
    catch (const Json::exception& error)
    {
        throw std::runtime_error("Invalid project JSON: " + std::string(error.what()));
    }
}

std::string serializeProjectSnapshot(const Project& project)
{
    try
    {
        auto root = writeProject(project);
        for (std::size_t i = 0; i < sourceCount; ++i)
        {
            const auto id = static_cast<SourceId>(i);
            const auto it = root["passes"].find(sourceName(id));
            if (it != root["passes"].end())
                (*it)["sourceFile"] = project.getSourceFile(id);
        }
        return root.dump(2) + "\n";
    }
    catch (const Json::exception& error)
    {
        throw std::runtime_error("Cannot encode project JSON: " + std::string(error.what()));
    }
}

void saveProject(const std::filesystem::path& path, const Project& project, std::vector<FileRevision>* revisions)
{
    try
    {
        const auto root = writeProject(project);
        std::vector<std::string> ignored;
        static_cast<void>(readProject(root, ignored));
        if (!path.parent_path().empty() && !std::filesystem::is_directory(path.parent_path()))
            throw std::runtime_error("Project directory does not exist: " + path.parent_path().string());
        auto stored = root;
        stored["version"] = 3;
        std::set<std::filesystem::path> usedPaths;
        auto writtenRevisions = std::vector<FileRevision> {};
        for (std::size_t i = 0; i < sourceCount; ++i)
        {
            const auto id = static_cast<SourceId>(i);
            auto it = stored["passes"].find(sourceName(id));
            if (it == stored["passes"].end())
                continue;
            const auto& sourceFile = project.getSourceFile(id);
            validatePath(sourceFile, std::string("$.passes.") + sourceName(id) + ".sourceFile");
            const auto sourcePath = (path.parent_path() / utf8Path(sourceFile)).lexically_normal();
            if (!usedPaths.insert(std::filesystem::absolute(sourcePath)).second ||
                std::filesystem::absolute(sourcePath) == std::filesystem::absolute(path).lexically_normal())
                throw std::runtime_error("Shader source paths must be distinct from each other and the project file");
            it->erase("source");
            (*it)["sourceFile"] = sourceFile;
        }
        for (std::size_t i = 0; i < sourceCount; ++i)
        {
            const auto id = static_cast<SourceId>(i);
            const auto* name = sourceName(id);
            const auto it = stored["passes"].find(name);
            if (it != stored["passes"].end())
            {
                const auto sourcePath = path.parent_path() / utf8Path((*it)["sourceFile"].get<std::string>());
                if (!sourcePath.parent_path().empty())
                    std::filesystem::create_directories(sourcePath.parent_path());
                const auto contents = root["passes"][name]["source"].get<std::string>();
                writeAtomically(sourcePath, contents);
                writtenRevisions.push_back({sourcePath.lexically_normal(), contents});
            }
        }
        const auto manifest = stored.dump(2) + "\n";
        writeAtomically(path, manifest);
        writtenRevisions.insert(writtenRevisions.begin(), {path, manifest});
        if (revisions != nullptr)
            *revisions = std::move(writtenRevisions);
    }
    catch (const Json::exception& error)
    {
        throw std::runtime_error("Cannot encode project JSON: " + std::string(error.what()));
    }
}

} // namespace Ftoy::Project
