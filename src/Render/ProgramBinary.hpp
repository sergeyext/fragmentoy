#pragma once

#include <cstdint>
#include <vector>


namespace Ftoy::Render
{
struct ProgramBinary
{
    std::uint32_t format = 0;
    std::vector<std::uint8_t> bytes;
};
}
