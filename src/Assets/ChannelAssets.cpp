#include <algorithm>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>

#include <stb_image.h>
#include <nlohmann/json.hpp>

#include "ChannelAssets.hpp"


namespace Ftoy::Assets
{

namespace fs = std::filesystem;

static std::string pathUtf8(const fs::path& path)
{
    const auto bytes = path.generic_u8string();
    return {bytes.begin(), bytes.end()};
}

std::vector<ChannelAsset> channelAssets(const fs::path& root)
{
    std::vector<ChannelAsset> assets;
    nlohmann::json manifest;
    if (fs::is_directory(root / "textures") || fs::is_directory(root / "cubemaps") ||
        fs::is_directory(root / "volumes") || fs::is_directory(root / "videos"))
    {
        std::ifstream input(root / "assets.json");
        if (!input)
            throw std::runtime_error("Cannot open asset manifest: " + pathUtf8(root / "assets.json"));
        try { input >> manifest; }
        catch (const std::exception& error)
        {
            throw std::runtime_error("Invalid asset manifest " + pathUtf8(root / "assets.json") + ": " + error.what());
        }
    }
    for (const auto& directory : {root / "textures", root / "cubemaps", root / "volumes", root / "videos"})
    {
        if (!fs::is_directory(directory))
            continue;
        const bool video = directory.filename() == "videos";
        const bool cube = directory.filename() == "cubemaps";
        const bool volume = directory.filename() == "volumes";
        const auto kind = cube ? Render::StaticMediaKind::Cubemap :
            volume ? Render::StaticMediaKind::Volume : Render::StaticMediaKind::Texture2D;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            auto path = entry.path();
            if (cube)
            {
                if (!entry.is_directory())
                    continue;
                path /= entry.path().filename();
                path += ".jpg";
                if (!fs::is_regular_file(path))
                    path.replace_extension(".png");
            }
            const bool supported = video ? (path.extension() == ".webm" || path.extension() == ".ogv") :
                volume ? path.extension() == ".bin" :
                (path.extension() == ".png" || path.extension() == ".jpg");
            if (fs::is_regular_file(path) && supported)
            {
                const auto id = path.stem().string();
                const auto category = video ? "videos" : cube ? "cubemaps" : volume ? "volumes" : "textures";
                try
                {
                    const auto& record = manifest.at(category).at(id);
                    ChannelAsset asset{path, kind, {}, {}, {}};
                    asset.name = record.at("name").get<std::string>();
                    const auto& channels = record.at("channels");
                    if (asset.name.empty() || !channels.is_number_integer())
                        throw std::runtime_error("invalid name or channels");
                    asset.format.channels = channels.get<int>();
                    if (asset.format.channels < 1 || asset.format.channels > 4)
                        throw std::runtime_error("channels must be 1..4");
                    const auto type = record.at("componentType").get<std::string>();
                    if (type == "uint8") asset.format.componentType = Render::PixelFormat::ComponentType::UInt8;
                    else if (type == "uint16") asset.format.componentType = Render::PixelFormat::ComponentType::UInt16;
                    else throw std::runtime_error("unsupported componentType " + type);
                    if (video)
                    {
                        const auto width = record.at("width").get<int>();
                        const auto height = record.at("height").get<int>();
                        if (width <= 0 || height <= 0 || asset.format.channels != 4 ||
                            asset.format.componentType != Render::PixelFormat::ComponentType::UInt8)
                            throw std::runtime_error("invalid video dimensions or decoded format");
                        asset.dimensions = std::array {width, height, 1};
                        asset.isVideo = true;
                        asset.previewPath = root / "video_previews" / (id + ".png");
                    }
                    assets.push_back(std::move(asset));
                }
                catch (const std::exception& e)
                {
                    throw std::runtime_error("Invalid asset manifest entry " + std::string(category) + "/" + id + ": " + e.what());
                }
            }
        }
    }
    std::ranges::sort(assets, [](const auto& a, const auto& b)
    {
        return a.path < b.path;
    });
    return assets;
}

ChannelAsset resolveChannelAsset(
    const Project::ProjectChannel& channel,
    std::span<const ChannelAsset> catalog,
    const fs::path& projectPath)
{
    const auto kind = channel.source == Project::ChannelSource::Cubemap ? Render::StaticMediaKind::Cubemap :
        channel.source == Project::ChannelSource::Volume ? Render::StaticMediaKind::Volume :
        Render::StaticMediaKind::Texture2D;
    if (!channel.assetId.empty())
    {
        const fs::path id(std::u8string(channel.assetId.begin(), channel.assetId.end()));
        const auto found = std::ranges::find_if(catalog, [&](const ChannelAsset& asset)
        {
            return asset.isVideo == (channel.source == Project::ChannelSource::Video) &&
                   asset.kind == kind && asset.path.stem() == id;
        });
        if (found == catalog.end())
            throw std::runtime_error("Unresolved asset ID: " + channel.assetId);
        return *found;
    }
    if (projectPath.empty())
        throw std::runtime_error("Relative asset has no project directory");
    const fs::path relative(std::u8string(channel.assetPath.begin(), channel.assetPath.end()));
    ChannelAsset asset {fs::weakly_canonical(projectPath.parent_path() / relative), kind, {}, {}, {}};
    asset.isVideo = channel.source == Project::ChannelSource::Video;
    return asset;
}

Render::ImageChannel decodeChannel(const ChannelAsset& asset, bool flip)
{
    if (asset.isVideo) throw std::runtime_error("Video is not a static image: " + asset.path.string());
    Render::ImageChannel result;
    result.kind = asset.kind;
    result.format = asset.format;
    if (asset.kind == Render::StaticMediaKind::Volume)
    {
        std::ifstream file(asset.path, std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        if (size < 20)
            throw std::runtime_error("Cannot read volume header: " + asset.path.string());
        file.seekg(0);
        std::array<unsigned char, 20> header{};
        if (!file.read(reinterpret_cast<char*>(header.data()), header.size()))
            throw std::runtime_error("Cannot read volume header: " + asset.path.string());
        const auto dimension = [&](const int offset)
        {
            return static_cast<std::uint32_t>(header[offset]) |
                (static_cast<std::uint32_t>(header[offset + 1]) << 8) |
                (static_cast<std::uint32_t>(header[offset + 2]) << 16) |
                (static_cast<std::uint32_t>(header[offset + 3]) << 24);
        };
        if (header[0] != 'B' || header[1] != 'I' || header[2] != 'N' || header[3] != 0)
            throw std::runtime_error("Invalid volume magic: " + asset.path.string());
        const auto width = dimension(4), height = dimension(8), depth = dimension(12);
        const auto channels = header[16];
        if (width == 0 || height == 0 || depth == 0 || width > std::numeric_limits<int>::max() ||
            height > std::numeric_limits<int>::max() || depth > std::numeric_limits<int>::max())
            throw std::runtime_error("Invalid volume dimensions: " + asset.path.string());
        if ((channels != 1 && channels != 4) || header[17] != 0 || header[18] != 0 || header[19] != 0)
            throw std::runtime_error("Unsupported volume format: " + asset.path.string());
        // Relative assets have no manifest name or authoritative pixel format.
        if (!asset.name.empty() && (asset.format.channels != channels ||
            asset.format.componentType != Render::PixelFormat::ComponentType::UInt8))
            throw std::runtime_error("Volume format does not match manifest: " + asset.path.string());
        std::size_t payload = channels;
        for (const auto axis : {width, height, depth})
        {
            if (axis > std::numeric_limits<std::size_t>::max() / payload)
                throw std::runtime_error("Volume size overflow: " + asset.path.string());
            payload *= axis;
        }
        if (static_cast<std::uintmax_t>(size - std::streamoff{20}) != payload)
            throw std::runtime_error("Invalid volume payload size: " + asset.path.string());
        result.width = static_cast<int>(width);
        result.height = static_cast<int>(height);
        result.depth = static_cast<int>(depth);
        result.format = {channels, Render::PixelFormat::ComponentType::UInt8};
        result.pixels[0].resize(payload);
        if (!file.read(reinterpret_cast<char*>(result.pixels[0].data()), static_cast<std::streamsize>(payload)))
            throw std::runtime_error("Cannot read volume payload: " + asset.path.string());
        return result;
    }
    // Map the bundled files to GL face order, starting with the unsuffixed file.
    for (int face = 0; face < (asset.kind == Render::StaticMediaKind::Cubemap ? 6 : 1); ++face)
    {
        auto path = asset.path;
        if (face != 0)
        {
            auto filename = path.stem();
            filename += "_" + std::to_string(face);
            filename += path.extension();
            path.replace_filename(filename);
        }
        const auto pathBytes = path.u8string();
        const std::string description(pathBytes.begin(), pathBytes.end());
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        if (size <= 0 || size > std::numeric_limits<int>::max())
            throw std::runtime_error("Cannot read " + description);
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
            throw std::runtime_error("Cannot read " + description);

        int width = 0, height = 0, components = 0;
        const bool sixteen = asset.format.componentType == Render::PixelFormat::ComponentType::UInt16;
        // Always decode RGBA, then select components: requesting one component from stb
        // would compute luminance instead of preserving red.
        std::unique_ptr<void, decltype(&stbi_image_free)> pixels(
            sixteen ? static_cast<void*>(stbi_load_16_from_memory(bytes.data(), static_cast<int>(size), &width, &height, &components, 4))
                    : static_cast<void*>(stbi_load_from_memory(bytes.data(), static_cast<int>(size), &width, &height, &components, 4)),
            stbi_image_free);
        if (!pixels)
            throw std::runtime_error("Cannot decode " + description);
        if (face == 0)
        {
            result.width = width;
            result.height = height;
        }
        if (width != result.width || height != result.height ||
            (asset.kind == Render::StaticMediaKind::Cubemap && width != height))
            throw std::runtime_error("Invalid cubemap face dimensions in " + description);

        const std::size_t componentSize = sixteen ? 2 : 1;
        const auto stride = static_cast<std::size_t>(width) * asset.format.channels * componentSize;
        auto& destination = result.pixels[face];
        destination.resize(stride * height);
        const auto* source = static_cast<const unsigned char*>(pixels.get());
        for (int row = 0; row < height; ++row)
        {
            const int sourceRow = flip && asset.kind == Render::StaticMediaKind::Texture2D ? height - 1 - row : row;
            for (int x = 0; x < width; ++x)
                std::copy_n(source + (static_cast<std::size_t>(sourceRow) * width + x) * 4 * componentSize,
                            asset.format.channels * componentSize,
                            destination.data() + static_cast<std::size_t>(row) * stride + x * asset.format.channels * componentSize);
        }
    }
    return result;
}

} // namespace Ftoy::Assets
