#pragma once

#include <cstdint>


namespace Ftoy::Render
{
enum class SpirvOptimization : std::uint8_t
{
    Conservative = 0,
    Performance = 1,
    Size = 2
};
}
