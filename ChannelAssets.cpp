#include "ChannelAssets.hpp"

#include <stb_image.h>

#include <algorithm>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>

namespace fs = std::filesystem;

std::vector<ChannelAsset> channelAssets(const fs::path& root)
{
    std::vector<ChannelAsset> assets;
    for (const auto& directory : {root / "textures", root / "cubemaps"}) {
        if (!fs::is_directory(directory))
            continue;
        const bool cube = directory.filename() == "cubemaps";
        for (const auto& entry : fs::directory_iterator(directory)) {
            auto path = entry.path();
            if (cube) {
                if (!entry.is_directory())
                    continue;
                path /= entry.path().filename();
                path += ".jpg";
                if (!fs::is_regular_file(path))
                    path.replace_extension(".png");
            }
            if (fs::is_regular_file(path) &&
                (path.extension() == ".png" || path.extension() == ".jpg"))
                assets.push_back({path, cube});
        }
    }
    std::sort(assets.begin(), assets.end(), [](const auto& a, const auto& b) {
        return a.path < b.path;
    });
    return assets;
}

ImageChannel decodeChannel(const ChannelAsset& asset, bool flip)
{
    ImageChannel result;
    result.cube = asset.cube;
    // Map the bundled files to GL face order, starting with the unsuffixed file.
    for (int face = 0; face < (asset.cube ? 6 : 1); ++face) {
        auto path = asset.path;
        if (face != 0)
            path.replace_filename(path.stem().string() + "_" + std::to_string(face) + path.extension().string());
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        if (size <= 0 || size > std::numeric_limits<int>::max())
            throw std::runtime_error("Cannot read " + path.string());
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
            throw std::runtime_error("Cannot read " + path.string());

        int width = 0, height = 0, components = 0;
        const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(bytes.data(), static_cast<int>(size), &width, &height, &components, 4),
            stbi_image_free);
        if (!pixels)
            throw std::runtime_error("Cannot decode " + path.string());
        if (face == 0) {
            result.width = width;
            result.height = height;
        }
        if (width != result.width || height != result.height || (asset.cube && width != height))
            throw std::runtime_error("Invalid cubemap face dimensions in " + path.string());

        const auto stride = static_cast<std::size_t>(width) * 4;
        auto& destination = result.pixels[face];
        destination.resize(stride * height);
        for (int row = 0; row < height; ++row) {
            const int sourceRow = flip && !asset.cube ? height - 1 - row : row;
            std::copy_n(pixels.get() + stride * sourceRow, stride, destination.data() + stride * row);
        }
    }
    return result;
}
