#pragma once

#include <filesystem>
#include <span>
#include <vector>

#include "Project/Project.hpp"
#include "Render/ImageInputs.hpp"


namespace Ftoy::Assets
{

struct ChannelAsset
{
    std::filesystem::path path;
    Render::StaticMediaKind kind = Render::StaticMediaKind::Texture2D;
    std::string name;
    Render::PixelFormat format;
    std::optional<std::array<int, 3>> dimensions;
    bool isVideo = false;
    std::filesystem::path previewPath {};
};

std::vector<ChannelAsset> channelAssets(const std::filesystem::path& root);
ChannelAsset resolveChannelAsset(
    const Project::ProjectChannel& channel,
    std::span<const ChannelAsset> catalog,
    const std::filesystem::path& projectPath);
Render::ImageChannel decodeChannel(const ChannelAsset& asset, bool flip);

} // namespace Ftoy::Assets
