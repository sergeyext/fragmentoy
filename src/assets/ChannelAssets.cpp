#include <algorithm>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>

#include <stb_image.h>
#include <nlohmann/json.hpp>

#include "ChannelAssets.hpp"


namespace assets
{

namespace fs = std::filesystem;

std::vector<ChannelAsset> channelAssets(const fs::path& root)
{
    std::vector<ChannelAsset> assets;
    nlohmann::json manifest;
    if (fs::is_directory(root / "textures") || fs::is_directory(root / "cubemaps"))
    {
        std::ifstream input(root / "assets.json");
        if (!input)
            throw std::runtime_error("Cannot open asset manifest: " + (root / "assets.json").string());
        try { input >> manifest; }
        catch (const std::exception& e) { throw std::runtime_error("Invalid asset manifest: " + std::string(e.what())); }
    }
    for (const auto& directory : {root / "textures", root / "cubemaps"})
    {
        if (!fs::is_directory(directory))
            continue;
        const bool cube = directory.filename() == "cubemaps";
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
            if (fs::is_regular_file(path) && (path.extension() == ".png" || path.extension() == ".jpg"))
            {
                const auto id = path.stem().string();
                const auto category = cube ? "cubemaps" : "textures";
                try
                {
                    const auto& record = manifest.at(category).at(id);
                    ChannelAsset asset{path, cube, {}, {}, {}};
                    asset.name = record.at("name").get<std::string>();
                    const auto& channels = record.at("channels");
                    if (asset.name.empty() || !channels.is_number_integer())
                        throw std::runtime_error("invalid name or channels");
                    asset.format.channels = channels.get<int>();
                    if (asset.format.channels < 1 || asset.format.channels > 4)
                        throw std::runtime_error("channels must be 1..4");
                    const auto type = record.at("componentType").get<std::string>();
                    if (type == "uint8") asset.format.componentType = render::PixelFormat::ComponentType::UInt8;
                    else if (type == "uint16") asset.format.componentType = render::PixelFormat::ComponentType::UInt16;
                    else throw std::runtime_error("unsupported componentType " + type);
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
    const project::ProjectChannel& channel,
    std::span<const ChannelAsset> catalog,
    const fs::path& projectPath)
{
    const bool cube = channel.source == project::ChannelSource::Cubemap;
    if (!channel.assetId.empty())
    {
        const fs::path id(std::u8string(channel.assetId.begin(), channel.assetId.end()));
        const auto found = std::ranges::find_if(catalog, [&](const ChannelAsset& asset)
        {
            return asset.cube == cube && asset.path.stem() == id;
        });
        if (found == catalog.end())
            throw std::runtime_error("Unresolved asset ID: " + channel.assetId);
        return *found;
    }
    if (projectPath.empty())
        throw std::runtime_error("Relative asset has no project directory");
    const fs::path relative(std::u8string(channel.assetPath.begin(), channel.assetPath.end()));
    return {fs::weakly_canonical(projectPath.parent_path() / relative), cube, {}, {}, {}};
}

render::ImageChannel decodeChannel(const ChannelAsset& asset, bool flip)
{
    render::ImageChannel result;
    result.cube = asset.cube;
    result.format = asset.format;
    // Map the bundled files to GL face order, starting with the unsuffixed file.
    for (int face = 0; face < (asset.cube ? 6 : 1); ++face)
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
        const bool sixteen = asset.format.componentType == render::PixelFormat::ComponentType::UInt16;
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
        if (width != result.width || height != result.height || (asset.cube && width != height))
            throw std::runtime_error("Invalid cubemap face dimensions in " + description);

        const std::size_t componentSize = sixteen ? 2 : 1;
        const auto stride = static_cast<std::size_t>(width) * asset.format.channels * componentSize;
        auto& destination = result.pixels[face];
        destination.resize(stride * height);
        const auto* source = static_cast<const unsigned char*>(pixels.get());
        for (int row = 0; row < height; ++row)
        {
            const int sourceRow = flip && !asset.cube ? height - 1 - row : row;
            for (int x = 0; x < width; ++x)
                std::copy_n(source + (static_cast<std::size_t>(sourceRow) * width + x) * 4 * componentSize,
                            asset.format.channels * componentSize,
                            destination.data() + static_cast<std::size_t>(row) * stride + x * asset.format.channels * componentSize);
        }
    }
    return result;
}

} // namespace assets
