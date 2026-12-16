#pragma once

#include <optional>

#include <imgui.h>


namespace Ftoy::Ui
{
inline constexpr bool defaultShowFrameTime = true;

struct PlaybackMetricRow
{
    ImVec2 timeMin, timeMax;
    ImVec2 metricMin, metricMax;
    ImVec2 resolutionMin, resolutionMax;
};

void drawPlaybackMetric(bool& showFrameTime, std::optional<double> milliseconds);
[[nodiscard]] PlaybackMetricRow drawPlaybackMetricRow(
    bool& showFrameTime, double seconds, std::optional<double> milliseconds, int width, int height);
}
