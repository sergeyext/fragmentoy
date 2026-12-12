#include <algorithm>
#include <exception>
#include <cstring>
#include <iostream>
#include <vector>

#include <GL/glew.h>

#include "ChannelThumbnails.hpp"


namespace Ftoy::Platform
{

ChannelThumbnails::~ChannelThumbnails()
{
    truncate(0);
}

std::optional<std::array<int, 3>> ChannelThumbnails::add(const Assets::ChannelAsset& asset)
{
    if (asset.isVideo && asset.previewPath.empty())
    {
        textures.push_back(0);
        return asset.dimensions;
    }
    unsigned texture = 0;
    std::optional<std::array<int, 3>> dimensions;
    try
    {
        auto previewAsset = asset;
        if (asset.isVideo)
        {
            previewAsset.path = asset.previewPath;
            previewAsset.isVideo = false;
        }
        const auto image = Assets::decodeChannel(previewAsset, false);
        dimensions = asset.isVideo ? asset.dimensions : std::optional {std::array {image.width, image.height, image.depth}};
        const int width = std::min(image.width, 128);
        const int height = std::min(image.height, 128);
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
        const auto slice = asset.kind == Render::StaticMediaKind::Volume ? image.depth / 2 : 0;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const auto src = ((static_cast<std::size_t>(slice) * image.height + y * image.height / height) *
                                  image.width + x * image.width / width) * image.format.channels;
                const auto dst = (static_cast<std::size_t>(y) * width + x) * 4;
                const auto component = [&](const int channel)
                {
                    const auto index = src + channel;
                    if (image.format.componentType == Render::PixelFormat::ComponentType::UInt8)
                        return image.pixels[0][index];
                    std::uint16_t value = 0;
                    std::memcpy(&value, image.pixels[0].data() + index * 2, sizeof(value));
                    return static_cast<unsigned char>(value >> 8);
                };
                pixels[dst] = component(0);
                pixels[dst + 1] = image.format.channels == 1 ? pixels[dst] : component(1);
                pixels[dst + 2] = image.format.channels < 3 ? (image.format.channels == 1 ? pixels[dst] : 0) : component(2);
                pixels[dst + 3] = image.format.channels == 4 && asset.kind != Render::StaticMediaKind::Volume
                    ? component(3) : 255;
            }
        }
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        GLint unpackBuffer = 0, alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0;
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    catch (const std::exception& error)
    {
        std::cerr << "Thumbnail: " << error.what() << '\n';
        if (asset.isVideo) dimensions = asset.dimensions;
    }
    textures.push_back(texture);
    return dimensions;
}

void ChannelThumbnails::truncate(const std::size_t count)
{
    if (count < textures.size())
    {
        glDeleteTextures(static_cast<GLsizei>(textures.size() - count), textures.data() + count);
        textures.resize(count);
    }
}

unsigned ChannelThumbnails::getTexture(const std::size_t index) const
{
    return textures[index];
}

} // namespace Ftoy::Platform
