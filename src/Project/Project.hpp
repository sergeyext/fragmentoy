#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ChannelSource.h"
#include "SourceId.h"

namespace Ftoy::Project
{

[[nodiscard]] constexpr std::size_t sourceIndex(const SourceId id)
{
    return static_cast<std::size_t>(id);
}

inline constexpr auto sourceCount = sourceIndex(SourceId::Count);
// Precondition: index identifies Buffer A-D (0-3).
[[nodiscard]] constexpr SourceId bufferSourceId(const int index)
{
    return static_cast<SourceId>(static_cast<int>(SourceId::BufferA) + index);
}

[[nodiscard]] constexpr int bufferIndex(const SourceId id)
{
    if (id < SourceId::BufferA || id > SourceId::BufferD)
        return -1;
    return static_cast<int>(id) - static_cast<int>(SourceId::BufferA);
}

[[nodiscard]] constexpr const char* sourceName(const SourceId id)
{
    switch (id)
    {
    case SourceId::Image: return "image";
    case SourceId::BufferA: return "bufferA";
    case SourceId::BufferB: return "bufferB";
    case SourceId::BufferC: return "bufferC";
    case SourceId::BufferD: return "bufferD";
    case SourceId::Common: return "common";
    case SourceId::CubeA: return "cubeA";
    case SourceId::Sound: return "sound";
    case SourceId::VolumeA: return "volumeA";
    case SourceId::Count: break;
    }
    return "";
}

[[nodiscard]] constexpr std::optional<SourceId> sourceIdForName(const std::string_view name)
{
    for (std::size_t i = 0; i < sourceCount; ++i)
    {
        const auto id = static_cast<SourceId>(i);
        if (name == sourceName(id))
            return id;
    }
    return std::nullopt;
}

struct ProjectSampler
{
    enum class Filter : uint8_t
    {
        Nearest = 0,
        Linear = 1,
        Mipmap = 2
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
    std::array<std::string, sourceCount> sourceFiles { "image.glsl", "buffer-a.glsl", "buffer-b.glsl",
        "buffer-c.glsl", "buffer-d.glsl", "common.glsl", "cube-a.glsl", "sound.glsl", "volume-a.glsl" };
    std::optional<std::string> common;
    std::array<std::optional<ProjectPass>, 4> buffers {};
    std::optional<ProjectPass> cubeA;
    std::optional<ProjectPass> volumeA;
    std::optional<ProjectPass> sound;
    ProjectPass image;

    [[nodiscard]] const ProjectPass* getPass(const SourceId id) const
    {
        switch (id)
        {
        case SourceId::Image: return &image;
        case SourceId::CubeA: return cubeA ? &*cubeA : nullptr;
        case SourceId::Sound: return sound ? &*sound : nullptr;
        case SourceId::VolumeA: return volumeA ? &*volumeA : nullptr;
        default:
            const auto index = bufferIndex(id);
            return index >= 0 && buffers[index] ? &*buffers[index] : nullptr;
        }
    }

    [[nodiscard]] ProjectPass* getPass(const SourceId id)
    {
        return const_cast<ProjectPass*>(std::as_const(*this).getPass(id));
    }

    [[nodiscard]] const std::string* getSource(const SourceId id) const
    {
        if (id == SourceId::Common)
            return common ? &*common : nullptr;
        const auto* pass = getPass(id);
        return pass ? &pass->source : nullptr;
    }

    [[nodiscard]] std::string* getSource(const SourceId id)
    {
        return const_cast<std::string*>(std::as_const(*this).getSource(id));
    }

    [[nodiscard]] const std::string& getSourceFile(const SourceId id) const
    {
        return sourceFiles.at(sourceIndex(id));
    }

    [[nodiscard]] std::string& getSourceFile(const SourceId id)
    {
        return sourceFiles.at(sourceIndex(id));
    }

    [[nodiscard]] bool operator==(const Project&) const = default;
};

} // namespace Ftoy::Project
