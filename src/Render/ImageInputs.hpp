#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>


namespace Ftoy::Render
{

inline constexpr int KeyboardWidth = 256;
inline constexpr int KeyboardRows = 3;

enum class StaticMediaKind { Texture2D, Cubemap, Volume };

struct PixelFormat
{
    enum class ComponentType { UInt8, UInt16 };
    int channels = 4;
    ComponentType componentType = ComponentType::UInt8;
};

// Pixels are tightly packed, interleaved components in RGBA order; UInt16 is native endian.
struct ImageChannel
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
    StaticMediaKind kind = StaticMediaKind::Texture2D;
    bool keyboard = false;
    bool cubeA = false;
    bool volumeA = false;
    // A transient identity shared by all bindings of the same decoded video.
    std::uint64_t videoId = 0;
    bool videoFlipY = false;
    // Borrowed only during compilation; never retained by the renderer.
    std::span<const std::uint8_t> videoFirstFrame;
    int buffer = -1;
    int width = 0, height = 0, depth = 1;
    PixelFormat format;
    std::array<std::vector<unsigned char>, 6> pixels;
};

struct ImagePass
{
    std::string source;
    std::array<ImageChannel, 4> channels{};
};

struct ImageProject
{
    std::string common;
    std::array<std::optional<ImagePass>, 4> buffers{};
    std::optional<ImagePass> cubeA;
    std::optional<ImagePass> volumeA;
    std::optional<ImagePass> sound;
    ImagePass image;
    // Transient identities distinguish a re-added pass from its last published instance.
    std::array<std::uint64_t, 4> bufferGenerations{};
    std::uint64_t cubeGeneration = 0;
    std::uint64_t volumeGeneration = 0;
};

struct ImageFrame
{
    float time = 0, delta = 1.0f / 60.0f, rate = 60;
    int frame = 0;
    std::array<float, 4> mouse{}, date{};
    std::array<std::uint8_t, KeyboardWidth * KeyboardRows> keyboard{};
};

} // namespace Ftoy::Render
