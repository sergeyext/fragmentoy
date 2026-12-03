#include <algorithm>
#include <exception>
#include <iostream>
#include <vector>

#include <GL/glew.h>

#include "ChannelThumbnails.hpp"


namespace platform
{

ChannelThumbnails::ChannelThumbnails(const std::vector<assets::ChannelAsset>& assets)
{
    for (const auto& asset : assets)
        add(asset);
}

ChannelThumbnails::~ChannelThumbnails()
{
    truncate(0);
}

unsigned ChannelThumbnails::add(const assets::ChannelAsset& asset)
{
    unsigned texture = 0;
    try
    {
        const auto image = assets::decodeChannel(asset, false);
        const int width = std::min(image.width, 128);
        const int height = std::min(image.height, 128);
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const auto src =
                    (static_cast<std::size_t>(y * image.height / height) * image.width + x * image.width / width) * 4;
                const auto dst = (static_cast<std::size_t>(y) * width + x) * 4;
                std::copy_n(image.pixels[0].data() + src, 4, pixels.data() + dst);
            }
        }
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    catch (const std::exception& error)
    {
        std::cerr << "Thumbnail: " << error.what() << '\n';
    }
    textures.push_back(texture);
    return texture;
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

} // namespace platform
