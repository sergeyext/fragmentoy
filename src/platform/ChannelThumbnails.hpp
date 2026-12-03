#pragma once

#include <cstddef>
#include <vector>

#include "assets/ChannelAssets.hpp"


namespace platform
{

class ChannelThumbnails
{
public:
    explicit ChannelThumbnails(const std::vector<assets::ChannelAsset>& assets);
    ~ChannelThumbnails();
    ChannelThumbnails(const ChannelThumbnails&) = delete;
    ChannelThumbnails& operator=(const ChannelThumbnails&) = delete;

    unsigned add(const assets::ChannelAsset& asset);
    void truncate(std::size_t count);
    [[nodiscard]] unsigned getTexture(std::size_t index) const;

private:
    std::vector<unsigned> textures;
};

} // namespace platform
