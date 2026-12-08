#pragma once

#include <cstdint>

namespace Ftoy::Project
{
enum class SourceId : uint8_t
{
    Image = 0,
    BufferA = 1,
    BufferB = 2,
    BufferC = 3,
    BufferD = 4,
    Common = 5,
    CubeA = 6,
    Sound = 7,
    VolumeA = 8,
    Count = 9
};
}
