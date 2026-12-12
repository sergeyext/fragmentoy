#include <algorithm>
#include <cmath>

#include "VideoTiming.hpp"


namespace Ftoy::Assets
{

VideoFrameInfo normalizeVideoTimestamp(VideoTimestampState& state, double pts, double duration)
{
    if (!std::isfinite(pts)) pts = state.haveOrigin ? state.origin + state.previous + state.previousDuration : 0;
    if (!state.haveOrigin)
    {
        state.origin = pts;
        state.haveOrigin = true;
    }
    pts -= state.origin;
    if (!std::isfinite(pts)) pts = state.previous;
    pts = std::max(0.0, pts);
    if (pts < state.previous) pts = state.previous;
    if (!std::isfinite(duration) || duration < 0) duration = 0;
    state.previous = pts;
    state.previousDuration = duration;
    return {pts, duration};
}

} // namespace Ftoy::Assets
