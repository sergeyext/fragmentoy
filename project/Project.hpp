#pragma once

#include <array>
#include <optional>
#include <string>

enum class ChannelSource { None, Texture2D, Cubemap, Buffer, Keyboard, Volume };

struct ProjectSampler {
    enum class Filter { Nearest, Linear, Mipmap };
    Filter filter = Filter::Linear;
    bool repeat = true;
    bool flipY = true;
    bool operator==(const ProjectSampler&) const = default;
};

struct ProjectChannel {
    ChannelSource source = ChannelSource::None;
    ProjectSampler sampler;
    std::string assetId;
    std::string assetPath;
    int buffer = -1;
    bool operator==(const ProjectChannel&) const = default;
};

struct ProjectPass {
    std::string source;
    std::array<ProjectChannel, 4> channels{};
    bool operator==(const ProjectPass&) const = default;
};

struct ProjectMetadata {
    std::string title;
    std::string author;
    std::string description;
    std::string createdDate;
    bool operator==(const ProjectMetadata&) const = default;
};

struct Project {
    ProjectMetadata metadata;
    std::optional<std::string> common;
    std::array<std::optional<ProjectPass>, 4> buffers{};
    ProjectPass image;
    bool operator==(const Project&) const = default;
};
