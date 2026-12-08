#pragma once

#include <array>
#include <optional>
#include <vector>

#include "Assets/ChannelAssets.hpp"


namespace Ftoy::Platform
{

class ChannelThumbnails
{
public:
    ChannelThumbnails() = default;
    ~ChannelThumbnails();
    ChannelThumbnails(const ChannelThumbnails&) = delete;
    ChannelThumbnails& operator=(const ChannelThumbnails&) = delete;

    std::optional<std::array<int, 3>> add(const Assets::ChannelAsset& asset);
    void truncate(std::size_t count);
    [[nodiscard]] unsigned getTexture(std::size_t index) const;

private:
    std::vector<unsigned> textures;
};

} // namespace Ftoy::Platform
