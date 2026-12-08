#include <algorithm>
#include <limits>

#include "Audio/AudioConfig.hpp"

#include "SoundSchedule.hpp"


namespace Ftoy::App
{
SoundPlan planSound(const std::uint64_t cursor, const std::uint64_t nextSample,
    const std::span<const SoundRange> ranges, const std::size_t queuedFrames, const std::size_t occupiedSlots)
{
    const auto first = std::max(cursor, nextSample);
    auto coverage = std::uint64_t { 0 };
    for (const auto& range : ranges)
    {
        const auto start = std::max(cursor, range.first);
        if (range.end > start)
            coverage += std::min<std::uint64_t>(range.end - start, Audio::targetQueuedFrames);
        if (coverage >= Audio::targetQueuedFrames)
            return { first, 0 };
    }
    const auto needed = (Audio::targetQueuedFrames - coverage + Audio::framesPerBlock - 1) / Audio::framesPerBlock;
    const auto occupied = std::min<std::size_t>(occupiedSlots, Audio::readbackSlotCount);
    const auto reserved = std::min<std::size_t>(Audio::queueCapacityFrames,
        std::min<std::size_t>(queuedFrames, Audio::queueCapacityFrames) + occupied * Audio::framesPerBlock);
    const auto capacity = (Audio::queueCapacityFrames - reserved) / Audio::framesPerBlock;
    static constexpr auto maxSample = static_cast<std::uint64_t>(std::numeric_limits<int>::max());
    const auto valid = first > maxSample ? 0 : (maxSample + 1 - first) / Audio::framesPerBlock;
    const auto count = std::min<std::uint64_t>({ needed, Audio::readbackSlotCount - occupied, capacity, valid });
    return { first, static_cast<std::size_t>(count) };
}
} // namespace Ftoy::App
