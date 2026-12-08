#pragma once

#include <cstddef>
#include <cstdint>
#include <span>


namespace Ftoy::App
{
struct SoundRange
{
    std::uint64_t first;
    std::uint64_t end;
};

struct SoundPlan
{
    std::uint64_t firstSample;
    std::size_t blockCount;
};

[[nodiscard]] SoundPlan planSound(std::uint64_t cursor, std::uint64_t nextSample,
    std::span<const SoundRange> ranges, std::size_t queuedFrames, std::size_t occupiedSlots);
} // namespace Ftoy::App
