#pragma once

#include "ImageRenderer.hpp"
#include "project/Project.hpp"

#include <filesystem>
#include <span>

struct ChannelAsset {
    std::filesystem::path path;
    bool cube = false;
};

std::vector<ChannelAsset> channelAssets(const std::filesystem::path& root);
ChannelAsset resolveChannelAsset(const ProjectChannel& channel, std::span<const ChannelAsset> catalog,
                                 const std::filesystem::path& projectPath);
ImageChannel decodeChannel(const ChannelAsset& asset, bool flip);
