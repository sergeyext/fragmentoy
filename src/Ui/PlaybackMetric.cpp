#include <imgui.h>

#include "PlaybackMetric.hpp"


namespace Ftoy::Ui
{
void drawPlaybackMetric(bool& showFrameTime, const std::optional<double> milliseconds)
{
    if (milliseconds)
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
}
