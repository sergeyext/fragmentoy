#pragma once

#include <cstdint>


namespace Ftoy::Render::UniformLocations
{
inline constexpr int32_t Resolution = 0;
inline constexpr int32_t Time = 1;
inline constexpr int32_t TimeDelta = 2;
inline constexpr int32_t FrameRate = 3;
inline constexpr int32_t SampleRate = 4;
inline constexpr int32_t Frame = 5;
inline constexpr int32_t Mouse = 6;
inline constexpr int32_t Date = 7;
inline constexpr int32_t ChannelTime = 8;
inline constexpr int32_t ChannelResolution = 12;
inline constexpr int32_t Channel0 = 16;
inline constexpr int32_t Channel1 = 17;
inline constexpr int32_t Channel2 = 18;
inline constexpr int32_t Channel3 = 19;
inline constexpr int32_t Internal = 20;
inline constexpr int32_t Count = Internal + 1;
}
