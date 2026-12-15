#include "FrameTimeAverage.hpp"


namespace Ftoy::Render
{
void FrameTimeAverage::add(const std::uint64_t nanoseconds, const Clock::time_point now)
{
    if (nanoseconds == 0)
        return;
    const auto sample = static_cast<double>(nanoseconds) / 1'000'000.0;
    if (sample > static_cast<double>(averagingInterval.count()))
    {
        milliseconds = sample;
        windowStart.reset();
        sumMilliseconds = 0.0;
        count = 0;
        return;
    }
    if (!milliseconds)
        milliseconds = sample;
    if (!windowStart)
        windowStart = now;
    sumMilliseconds += sample;
    ++count;
}

void FrameTimeAverage::update(const Clock::time_point now)
{
    if (!windowStart || now - *windowStart < averagingInterval)
        return;
    if (count != 0)
        milliseconds = sumMilliseconds / static_cast<double>(count);
    windowStart.reset();
    sumMilliseconds = 0.0;
    count = 0;
}

std::optional<double> FrameTimeAverage::getMilliseconds() const
{
    return milliseconds;
}
}
