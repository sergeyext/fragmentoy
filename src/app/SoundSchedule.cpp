#include <algorithm>
#include <limits>

#include "audio/AudioConfig.hpp"

#include "SoundSchedule.hpp"


namespace app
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
            coverage += std::min<std::uint64_t>(range.end - start, audio::targetQueuedFrames);
        if (coverage >= audio::targetQueuedFrames)
            return { first, 0 };
    }
    const auto needed = (audio::targetQueuedFrames - coverage + audio::framesPerBlock - 1) / audio::framesPerBlock;
    const auto occupied = std::min<std::size_t>(occupiedSlots, audio::readbackSlotCount);
    const auto reserved = std::min<std::size_t>(audio::queueCapacityFrames,
        std::min<std::size_t>(queuedFrames, audio::queueCapacityFrames) + occupied * audio::framesPerBlock);
    const auto capacity = (audio::queueCapacityFrames - reserved) / audio::framesPerBlock;
    const auto maxSample = static_cast<std::uint64_t>(std::numeric_limits<int>::max());
    const auto valid = first > maxSample ? 0 : (maxSample + 1 - first) / audio::framesPerBlock;
    const auto count = std::min<std::uint64_t>({ needed, audio::readbackSlotCount - occupied, capacity, valid });
    return { first, static_cast<std::size_t>(count) };
}
} // namespace app
