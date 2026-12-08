#pragma once

#include <array>
#include <optional>
#include <string>


namespace project
{
enum class ChannelSource
{
    None,
    Texture2D,
    Cubemap,
    Buffer,
    Keyboard,
    Volume,
    CubeA
};

struct ProjectSampler
{
    enum class Filter
    {
        Nearest,
        Linear,
        Mipmap
    };
    Filter filter = Filter::Linear;
    bool repeat = true;
    int anisotropy = 1;
    [[nodiscard]] bool operator==(const ProjectSampler&) const = default;
};

struct ProjectChannel
{
    ChannelSource source = ChannelSource::None;
    ProjectSampler sampler;
    bool flipY = true;
    std::string assetId;
    std::string assetPath;
    int buffer = -1;
    [[nodiscard]] bool operator==(const ProjectChannel&) const = default;
};

struct ProjectPass
{
    std::string source;
    std::array<ProjectChannel, 4> channels {};
    [[nodiscard]] bool operator==(const ProjectPass&) const = default;
};

struct ProjectMetadata
{
    std::string title;
    std::string author;
    std::string description;
    std::string createdDate;
    [[nodiscard]] bool operator==(const ProjectMetadata&) const = default;
};

struct Project
{
    ProjectMetadata metadata;
    std::array<std::string, 8> sourceFiles { "image.glsl", "common.glsl", "buffer-a.glsl",
        "buffer-b.glsl", "buffer-c.glsl", "buffer-d.glsl", "cube-a.glsl", "sound.glsl" };
    std::optional<std::string> common;
    std::array<std::optional<ProjectPass>, 4> buffers {};
    std::optional<ProjectPass> cubeA;
    std::optional<ProjectPass> sound;
    ProjectPass image;
    [[nodiscard]] bool operator==(const Project&) const = default;
};

} // namespace project
