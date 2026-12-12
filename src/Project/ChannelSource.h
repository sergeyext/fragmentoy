#pragma once

#include <cstdint>

namespace Ftoy::Project
{
enum class ChannelSource : uint8_t
{
    None = 0,
    Texture2D = 1,
    Cubemap = 2,
    Buffer = 3,
    Keyboard = 4,
    Volume = 5,
    CubeA = 6,
    VolumeA = 7,
    Video = 8
};
}
