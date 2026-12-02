#include "ProjectFile.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {
using Json = nlohmann::json;

[[noreturn]] void invalid(const std::string& where, const std::string& message)
{
    throw std::runtime_error(where + ": " + message);
}

void objectKeys(const Json& value, const std::string& where,
                std::initializer_list<std::string_view> allowed)
{
    if (!value.is_object())
        invalid(where, "expected object");
    for (auto it = value.begin(); it != value.end(); ++it) {
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end())
            invalid(where + "." + it.key(), "unsupported field");
    }
}

const Json& required(const Json& value, const char* key, const std::string& where)
{
    auto it = value.find(key);
    if (it == value.end())
        invalid(where + "." + key, "missing field");
    return *it;
}

std::string stringValue(const Json& value, const std::string& where)
{
    if (!value.is_string())
        invalid(where, "expected string");
    return value.get<std::string>();
}

void validateIdentifier(const std::string& value, const std::string& where)
{
    if (value.empty() || value.find('\0') != std::string::npos)
        invalid(where, "expected a non-empty string without NUL");
}

void validatePath(const std::string& value, const std::string& where)
{
    validateIdentifier(value, where);
    if (value.front() == '/' || value.find('\\') != std::string::npos ||
        (value.size() >= 2 && value[1] == ':'))
        invalid(where, "expected a relative path using forward slashes");
}

ProjectSampler readSampler(const Json& channel, const std::string& where)
{
    ProjectSampler sampler;
    const auto it = channel.find("sampler");
    if (it == channel.end())
        return sampler;
    objectKeys(*it, where + ".sampler", {"filter", "wrap", "flipY"});
    if (const auto field = it->find("filter"); field != it->end()) {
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
    if (const auto field = it->find("wrap"); field != it->end()) {
        const auto wrap = stringValue(*field, where + ".sampler.wrap");
        if (wrap == "repeat")
            sampler.repeat = true;
        else if (wrap == "clamp")
            sampler.repeat = false;
        else
            invalid(where + ".sampler.wrap", "unsupported wrap " + wrap);
    }
    if (const auto field = it->find("flipY"); field != it->end()) {
        if (!field->is_boolean())
            invalid(where + ".sampler.flipY", "expected boolean");
        sampler.flipY = field->get<bool>();
    }
    return sampler;
}

ProjectChannel readChannel(const Json& value, const std::string& where,
                           std::vector<std::string>& warnings)
{
    ProjectChannel channel;
    if (value.is_null())
        return channel;
    objectKeys(value, where, {"type", "sampler", "asset", "buffer"});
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
    else
        invalid(where + ".type", "unsupported channel type " + type);

    channel.sampler = readSampler(value, where);
    const bool assetType = channel.source == ChannelSource::Texture2D ||
                           channel.source == ChannelSource::Cubemap ||
                           channel.source == ChannelSource::Volume;
    if (assetType) {
        const auto& asset = required(value, "asset", where);
        objectKeys(asset, where + ".asset", {"id", "path"});
        if (asset.size() != 1)
            invalid(where + ".asset", "expected exactly one of id or path");
        if (const auto it = asset.find("id"); it != asset.end()) {
            channel.assetId = stringValue(*it, where + ".asset.id");
            validateIdentifier(channel.assetId, where + ".asset.id");
        } else {
            channel.assetPath = stringValue(required(asset, "path", where + ".asset"), where + ".asset.path");
            validatePath(channel.assetPath, where + ".asset.path");
        }
    } else if (value.contains("asset")) {
        invalid(where + ".asset", "not applicable to " + type);
    }
    if (channel.source == ChannelSource::Buffer) {
        const auto buffer = stringValue(required(value, "buffer", where), where + ".buffer");
        if (buffer.size() != 1 || buffer[0] < 'A' || buffer[0] > 'D')
            invalid(where + ".buffer", "expected A, B, C, or D");
        channel.buffer = buffer[0] - 'A';
    } else if (value.contains("buffer")) {
        invalid(where + ".buffer", "not applicable to " + type);
    }
    if (channel.source == ChannelSource::Keyboard || channel.source == ChannelSource::Volume)
        warnings.push_back(where + ": " + type + " channels are not supported yet");
    if (!channel.sampler.flipY &&
        (channel.source == ChannelSource::Cubemap || channel.source == ChannelSource::Buffer ||
         channel.source == ChannelSource::Keyboard || channel.source == ChannelSource::Volume))
        warnings.push_back(where + ": flipY is not supported for " + type + " channels");
    return channel;
}

ProjectPass readPass(const Json& value, const std::string& where,
                     std::vector<std::string>& warnings)
{
    objectKeys(value, where, {"source", "channels"});
    ProjectPass pass;
    pass.source = stringValue(required(value, "source", where), where + ".source");
    const auto& channels = required(value, "channels", where);
    if (!channels.is_array() || channels.size() != pass.channels.size())
        invalid(where + ".channels", "expected exactly four channels");
    for (std::size_t i = 0; i < pass.channels.size(); ++i)
        pass.channels[i] = readChannel(channels[i], where + ".channels[" + std::to_string(i) + "]", warnings);
    return pass;
}

Project readProject(const Json& root, std::vector<std::string>& warnings)
{
    const std::string rootLocation = "$";
    objectKeys(root, rootLocation, {"format", "version", "passes"});
    if (stringValue(required(root, "format", rootLocation), "$.format") != "fragmentoy")
        invalid("$.format", "unsupported project format");
    const auto& version = required(root, "version", rootLocation);
    if (!version.is_number_integer() || version != 1)
        invalid("$.version", "unsupported project version");
    const auto& passes = required(root, "passes", rootLocation);
    objectKeys(passes, "$.passes", {"image", "common", "bufferA", "bufferB", "bufferC", "bufferD"});
    Project project;
    project.image = readPass(required(passes, "image", "$.passes"), "$.passes.image", warnings);
    if (const auto it = passes.find("common"); it != passes.end()) {
        objectKeys(*it, "$.passes.common", {"source"});
        project.common = stringValue(required(*it, "source", "$.passes.common"), "$.passes.common.source");
    }
    for (int i = 0; i < 4; ++i) {
        const auto name = std::string("buffer") + static_cast<char>('A' + i);
        if (const auto it = passes.find(name); it != passes.end())
            project.buffers[i] = readPass(*it, "$.passes." + name, warnings);
    }
    const auto validateReferences = [&project](const ProjectPass& pass, const std::string& name) {
        for (std::size_t i = 0; i < pass.channels.size(); ++i) {
            const auto& channel = pass.channels[i];
            if (channel.source == ChannelSource::Buffer && !project.buffers[channel.buffer])
                invalid("$.passes." + name + ".channels[" + std::to_string(i) + "].buffer",
                        "referenced buffer is not enabled");
        }
    };
    validateReferences(project.image, "image");
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i])
            validateReferences(*project.buffers[i], std::string("buffer") + static_cast<char>('A' + i));
    return project;
}

Json writeChannel(const ProjectChannel& channel)
{
    if (channel.source == ChannelSource::None && channel.sampler == ProjectSampler{} &&
        channel.assetId.empty() && channel.assetPath.empty() && channel.buffer == -1)
        return nullptr;
    std::string type;
    switch (channel.source) {
    case ChannelSource::None: type = "none"; break;
    case ChannelSource::Texture2D: type = "texture2d"; break;
    case ChannelSource::Cubemap: type = "cubemap"; break;
    case ChannelSource::Buffer: type = "buffer"; break;
    case ChannelSource::Keyboard: type = "keyboard"; break;
    case ChannelSource::Volume: type = "volume"; break;
    default: throw std::runtime_error("Invalid project channel type");
    }
    std::string filter;
    switch (channel.sampler.filter) {
    case ProjectSampler::Filter::Nearest: filter = "nearest"; break;
    case ProjectSampler::Filter::Linear: filter = "linear"; break;
    case ProjectSampler::Filter::Mipmap: filter = "mipmap"; break;
    default: throw std::runtime_error("Invalid project sampler filter");
    }
    Json result = {{"type", type},
                   {"sampler", {{"filter", filter}, {"wrap", channel.sampler.repeat ? "repeat" : "clamp"},
                                {"flipY", channel.sampler.flipY}}}};
    if (!channel.assetId.empty() || !channel.assetPath.empty()) {
        result["asset"] = Json::object();
        if (!channel.assetId.empty())
            result["asset"]["id"] = channel.assetId;
        if (!channel.assetPath.empty())
            result["asset"]["path"] = channel.assetPath;
    }
    if (channel.buffer != -1) {
        if (channel.buffer < 0 || channel.buffer > 3)
            throw std::runtime_error("Invalid project buffer index");
        result["buffer"] = std::string(1, static_cast<char>('A' + channel.buffer));
    }
    return result;
}

Json writePass(const ProjectPass& pass)
{
    Json channels = Json::array();
    for (const auto& channel : pass.channels)
        channels.push_back(writeChannel(channel));
    return {{"source", pass.source}, {"channels", std::move(channels)}};
}

Json writeProject(const Project& project)
{
    Json passes = {{"image", writePass(project.image)}};
    if (project.common)
        passes["common"] = {{"source", *project.common}};
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i])
            passes[std::string("buffer") + static_cast<char>('A' + i)] = writePass(*project.buffers[i]);
    return {{"format", "fragmentoy"}, {"version", 1}, {"passes", std::move(passes)}};
}

void writeAtomically(const std::filesystem::path& path, const std::string& bytes)
{
    auto directory = path.parent_path();
    if (directory.empty())
        directory = ".";
#ifdef _WIN32
    std::filesystem::path temporary;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (unsigned attempt = 0; attempt < 1000 && file == INVALID_HANDLE_VALUE; ++attempt) {
        temporary = directory / (path.filename().wstring() + L".tmp." +
                    std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(attempt));
        file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            throw std::runtime_error("Cannot create temporary project file: Windows error " +
                                     std::to_string(GetLastError()));
    }
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create unique temporary project file");
    struct TempFile {
        HANDLE file;
        std::filesystem::path path;
        ~TempFile() {
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
            if (!path.empty()) DeleteFileW(path.c_str());
        }
    } guard{file, temporary};
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto count = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 0x7fffffff));
        DWORD written = 0;
        if (!WriteFile(guard.file, bytes.data() + offset, count, &written, nullptr) || written == 0)
            throw std::runtime_error("Cannot write project file: Windows error " + std::to_string(GetLastError()));
        offset += written;
    }
    const BOOL closed = CloseHandle(guard.file);
    guard.file = INVALID_HANDLE_VALUE;
    if (!closed)
        throw std::runtime_error("Cannot close project file: Windows error " + std::to_string(GetLastError()));
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace project file: Windows error " + std::to_string(GetLastError()));
    guard.path.clear();
#else
    auto pattern = (directory / (path.filename().string() + ".tmp.XXXXXX")).string();
    std::vector<char> temporary(pattern.begin(), pattern.end());
    temporary.push_back('\0');
    const int file = mkstemp(temporary.data());
    if (file < 0)
        throw std::runtime_error("Cannot create temporary project file: " + std::string(std::strerror(errno)));
    struct TempFile {
        int file;
        std::string path;
        ~TempFile() {
            if (file >= 0) close(file);
            if (!path.empty()) unlink(path.c_str());
        }
    } guard{file, temporary.data()};
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto written = write(guard.file, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            throw std::runtime_error("Cannot write project file: " + std::string(std::strerror(errno)));
        offset += static_cast<std::size_t>(written);
    }
    const int closed = close(guard.file);
    guard.file = -1;
    if (closed != 0)
        throw std::runtime_error("Cannot close project file: " + std::string(std::strerror(errno)));
    std::error_code error;
    std::filesystem::rename(guard.path, path, error);
    if (error)
        throw std::runtime_error("Cannot replace project file: " + error.message());
    guard.path.clear();
#endif
}

} // namespace

Project loadProject(const std::filesystem::path& path, std::vector<std::string>& warnings)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open project file: " + path.string());
    std::vector<std::string> newWarnings;
    try {
        std::map<int, std::set<std::string>> keys;
        Json root = Json::parse(file, [&keys](int depth, Json::parse_event_t event, Json& value) {
            if (event == Json::parse_event_t::object_start)
                keys[depth].clear();
            else if (event == Json::parse_event_t::key &&
                     !keys[depth - 1].insert(value.get<std::string>()).second)
                throw std::runtime_error("Invalid project JSON: duplicate key " + value.get<std::string>());
            else if (event == Json::parse_event_t::object_end)
                keys.erase(depth);
            return true;
        });
        if (file.bad())
            throw std::runtime_error("Cannot read project file: " + path.string());
        auto project = readProject(root, newWarnings);
        warnings.insert(warnings.end(), newWarnings.begin(), newWarnings.end());
        return project;
    } catch (const Json::exception& error) {
        throw std::runtime_error("Invalid project JSON: " + std::string(error.what()));
    }
}

void saveProject(const std::filesystem::path& path, const Project& project)
{
    try {
        const auto root = writeProject(project);
        std::vector<std::string> ignored;
        static_cast<void>(readProject(root, ignored));
        writeAtomically(path, root.dump(2) + "\n");
    } catch (const Json::exception& error) {
        throw std::runtime_error("Cannot encode project JSON: " + std::string(error.what()));
    }
}
