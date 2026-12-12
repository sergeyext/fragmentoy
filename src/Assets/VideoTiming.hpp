#pragma once

#include "Assets/VideoDecoder.hpp"


namespace Ftoy::Assets
{

struct VideoTimestampState
{
    bool haveOrigin = false;
    double origin = 0;
    double previous = 0;
    double previousDuration = 0;
};

// Missing PTS advances by the previous valid frame duration, or holds position
// when no duration is available. Invalid/negative durations are reported as zero.
VideoFrameInfo normalizeVideoTimestamp(VideoTimestampState& state, double pts, double duration);

} // namespace Ftoy::Assets
