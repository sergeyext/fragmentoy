#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>


namespace Ftoy::Render
{
class FrameTimeAverage
{
public:
    using Clock = std::chrono::steady_clock;

    void add(std::uint64_t nanoseconds, Clock::time_point now);
    void update(Clock::time_point now);
    [[nodiscard]] std::optional<double> getMilliseconds() const;

private:
    static constexpr auto averagingInterval = std::chrono::milliseconds(500);
    std::optional<Clock::time_point> windowStart;
    std::optional<double> milliseconds;
    double sumMilliseconds = 0.0;
    std::size_t count = 0;
};
}
