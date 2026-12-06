#pragma once

#include <filesystem>
#include <span>
#include <vector>

#include "project/Project.hpp"
#include "render/ImageInputs.hpp"


namespace assets
{

struct ChannelAsset
{
    std::filesystem::path path;
    render::StaticMediaKind kind = render::StaticMediaKind::Texture2D;
    std::string name;
    render::PixelFormat format;
    std::optional<std::array<int, 3>> dimensions;
};

std::vector<ChannelAsset> channelAssets(const std::filesystem::path& root);
ChannelAsset resolveChannelAsset(
    const project::ProjectChannel& channel,
    std::span<const ChannelAsset> catalog,
    const std::filesystem::path& projectPath);
render::ImageChannel decodeChannel(const ChannelAsset& asset, bool flip);

} // namespace assets
