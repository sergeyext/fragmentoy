#include <algorithm>
#include <array>
#include <cassert>
#include <string>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "Workspace.hpp"


namespace ui
{
enum class PlaybackIcon
{
    Restart,
    Play,
    Pause,
    Record,
    Sound,
    Fullscreen
};

static bool playbackButton(const char* label, PlaybackIcon icon, float size)
{
    ImGui::PushID(label);
    const bool pressed = ImGui::Button("##icon", {size, size});
    ImGui::SetItemTooltip("%s", label);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float unit = size / 24.0f;
    const auto point = [&](float x, float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
    auto* draw = ImGui::GetWindowDrawList();
    assert(draw != nullptr);
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    switch (icon)
    {
    case PlaybackIcon::Restart:
        draw->AddRectFilled(point(-6, -6), point(-4, 6), color);
        draw->AddTriangleFilled(point(-3, 0), point(4, -6), point(4, 6), color);
        break;
    case PlaybackIcon::Play:
        draw->AddTriangleFilled(point(-4, -6), point(6, 0), point(-4, 6), color);
        break;
    case PlaybackIcon::Pause:
        draw->AddRectFilled(point(-5, -6), point(-2, 6), color);
        draw->AddRectFilled(point(2, -6), point(5, 6), color);
        break;
    case PlaybackIcon::Record:
    {
        draw->AddCircleFilled(point(0, -4), 3.5f * unit, color);
        constexpr char labelText[] = "REC";
        const float textSize = 8.0f * unit;
        auto* font = ImGui::GetFont();
        assert(font != nullptr);
        const float textWidth = font->CalcTextSizeA(textSize, 100.0f, 0, labelText).x;
        draw->AddText(font, textSize, {center.x - textWidth * 0.5f, point(0, 1).y}, color, labelText);
        break;
    }
    case PlaybackIcon::Sound:
    {
        draw->AddRectFilled(point(-8, -2), point(-5, 2), color);
        draw->AddQuadFilled(point(-5, -2), point(0, -6), point(0, 6), point(-5, 2), color);
        for (const float offset : {0.0f, 3.0f})
        {
            const ImVec2 wave[] = {point(2 + offset, -3 - offset), point(4 + offset, 0), point(2 + offset, 3 + offset)};
            draw->AddPolyline(wave, 3, color, 1.4f * unit, ImDrawFlags_None);
        }
        break;
    }
    case PlaybackIcon::Fullscreen:
        for (const float x : {-1.0f, 1.0f})
            for (const float y : {-1.0f, 1.0f})
            {
                const ImVec2 corner[] = {point(x * 6, y * 2), point(x * 6, y * 6), point(x * 2, y * 6)};
                draw->AddPolyline(corner, 3, color, 1.8f * unit, ImDrawFlags_None);
            }
        break;
    }
    ImGui::PopID();
    return pressed;
}

static void editMetadataField(const char* label, const char* placeholder, std::string& value, bool multiline)
{
    ImGui::PushID(label);
    ImGui::BeginGroup();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine();
    if (value.empty())
        ImGui::TextDisabled("%s", placeholder);
    else if (multiline)
        ImGui::TextWrapped("%s", value.c_str());
    else
        ImGui::TextUnformatted(value.c_str());
    ImGui::EndGroup();
    if (ImGui::IsItemClicked())
        ImGui::OpenPopup("Edit");
    if (ImGui::BeginPopup("Edit"))
    {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(350.0f);
        const bool accept =
            multiline
                ? ImGui::InputTextMultiline("##value", &value, {350.0f, 110.0f}, ImGuiInputTextFlags_EnterReturnsTrue)
                : ImGui::InputTextWithHint("##value", placeholder, &value, ImGuiInputTextFlags_EnterReturnsTrue);
        if (accept)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

std::array<int, 2> Workspace::drawPreview(const ImVec2 size, WorkspaceFrame& frame)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const auto& io = ImGui::GetIO();
    const auto scale = io.DisplayFramebufferScale;
    const auto width = static_cast<int>(size.x * scale.x);
    const auto height = static_cast<int>(size.y * scale.y);
    auto clicked = false;
    if (width > 0 && height > 0)
    {
        ImGui::InvisibleButton("Image preview", size);
        clicked = ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }
    const app::PreviewInput input {
        width,
        height,
        (io.MousePos.x - origin.x) * scale.x,
        (origin.y + size.y - io.MousePos.y) * scale.y,
        clicked,
        ImGui::IsMouseDown(ImGuiMouseButton_Left)
    };
    const auto texture = frame.renderPreview(input);
    if (width > 0 && height > 0)
    {
        auto* draw = ImGui::GetWindowDrawList();
        assert(draw != nullptr);
        draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, 255));
        if (texture)
            draw->AddImage(
                static_cast<ImTextureID>(texture), origin, {origin.x + size.x, origin.y + size.y}, {0, 1}, {1, 0});
    }
    return std::array{width, height};
}

void Workspace::drawPreviewColumn(WorkspaceFrame& frame, const float columnWidth)
{
    ImGui::BeginChild("Preview column", {columnWidth, 0});
    const auto content = ImGui::GetContentRegionAvail();
    const float metadataHeight = ImGui::GetTextLineHeightWithSpacing() * 5.0f + 35.0f;
    const float previewWidth = std::max(0.0f, std::min(content.x, (content.y - metadataHeight) * 16.0f / 9.0f));
    const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
    const auto [width, height] = drawPreview(size, frame);
    const float buttonSize = std::max(24.0f, ImGui::GetFrameHeight());
    if (playbackButton("Restart", PlaybackIcon::Restart, buttonSize))
        frame.restart();
    ImGui::SameLine();
    if (playbackButton(
        frame.paused ? "Play" : "Pause", frame.paused ? PlaybackIcon::Play : PlaybackIcon::Pause, buttonSize))
        frame.togglePause();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%.2f s   %.1f fps   %d x %d", frame.playbackFrame.time, frame.playbackFrame.rate, width, height);
    ImGui::SameLine();
    const float actionWidth = buttonSize * 3 + ImGui::GetStyle().ItemSpacing.x * 2;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - actionWidth));
    playbackButton("Record", PlaybackIcon::Record, buttonSize);
    ImGui::SameLine();
    playbackButton("Sound", PlaybackIcon::Sound, buttonSize);
    ImGui::SameLine();
    if (playbackButton("Fullscreen", PlaybackIcon::Fullscreen, buttonSize))
        frame.toggleFullscreen = true;
    ImGui::Spacing();
    editMetadataField("Title", "Add title", project.metadata.title, false);
    editMetadataField("Author", "Add author", project.metadata.author, false);
    ImGui::TextDisabled("Created");
    ImGui::SameLine();
    ImGui::TextUnformatted(
        project.metadata.createdDate.empty() ? "Not saved yet" : project.metadata.createdDate.c_str());
    editMetadataField("Description", "Add description", project.metadata.description, true);
    ImGui::EndChild();
}

} // namespace ui
