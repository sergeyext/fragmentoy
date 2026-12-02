#pragma once

#include "ImageRenderer.hpp"

#include <filesystem>

struct ChannelAsset {
    std::filesystem::path path;
    bool cube = false;
};

std::vector<ChannelAsset> channelAssets(const std::filesystem::path& root);
ImageChannel decodeChannel(const ChannelAsset& asset, bool flip);
