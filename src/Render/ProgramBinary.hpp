#pragma once

#include <cstdint>
#include <span>
#include <vector>


namespace Ftoy::Render
{
struct ProgramBinary
{
    std::uint32_t format = 0;
    std::vector<std::uint8_t> bytes;
};

// Program IDs are in preparation order; zero denotes a candidate that did not link.
[[nodiscard]] std::vector<ProgramBinary> captureProgramBinaries(std::span<const unsigned> programs, int formats);
}
