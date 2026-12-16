#include <cmath>

#include <imgui.h>

#include "PlaybackMetric.hpp"


namespace Ftoy::Ui
{
void drawPlaybackMetric(bool& showFrameTime, const std::optional<double> milliseconds)
{
    const auto valid = milliseconds && std::isfinite(*milliseconds) && *milliseconds > 0.0 &&
        (showFrameTime || std::isfinite(1000.0 / *milliseconds));
    if (valid)
        ImGui::Text(showFrameTime ? "%.2f ms" : "%.2f fps", showFrameTime ? *milliseconds : 1000.0 / *milliseconds);
    else
        ImGui::TextUnformatted(showFrameTime ? "-- ms" : "-- fps");
    if (ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s", showFrameTime ? "Click to show fps" : "Click to show frame time");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        showFrameTime = !showFrameTime;
}

PlaybackMetricRow drawPlaybackMetricRow(bool& showFrameTime, const double seconds,
    const std::optional<double> milliseconds, const int width, const int height)
{
    auto row = PlaybackMetricRow {};
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%.2f s", seconds);
    row.timeMin = ImGui::GetItemRectMin();
    row.timeMax = ImGui::GetItemRectMax();
    const auto spacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    ImGui::SameLine(0.0f, spacing);
    ImGui::AlignTextToFramePadding();
    drawPlaybackMetric(showFrameTime, milliseconds);
    row.metricMin = ImGui::GetItemRectMin();
    row.metricMax = ImGui::GetItemRectMax();
    ImGui::SameLine(0.0f, spacing);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%d x %d", width, height);
    row.resolutionMin = ImGui::GetItemRectMin();
    row.resolutionMax = ImGui::GetItemRectMax();
    return row;
}
}
