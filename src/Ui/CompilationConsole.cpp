#include <algorithm>
#include <cassert>

#include <imgui.h>

#include "CompilationConsole.hpp"


namespace Ftoy::Ui
{
CompilationConsoleLayout compilationConsoleLayout(const ImVec2 available, const float frameHeight,
    const float spacing, const float fraction, const bool open, const bool fullscreen)
{
    const auto statusHeight = std::min(std::max(0.0f, available.y), frameHeight);
    const auto gap = std::min(spacing, std::max(0.0f, available.y - statusHeight));
    const auto bodyHeight = std::max(0.0f, available.y - statusHeight - gap);
    const auto splitterHeight = std::max(6.0f, gap);
    const auto splitHeight = bodyHeight - splitterHeight;
    const auto minimumPaneHeight = 2.0f * frameHeight;
    const auto showOutput = !fullscreen && open && available.x >= 3.0f && splitHeight >= 2.0f * minimumPaneHeight;
    const auto outputHeight = showOutput
        ? std::clamp(splitHeight * fraction, minimumPaneHeight, splitHeight - minimumPaneHeight) : 0.0f;
    const auto contentHeight = showOutput ? splitHeight - outputHeight : bodyHeight;
    return {statusHeight, bodyHeight, splitterHeight, splitHeight, minimumPaneHeight, outputHeight, contentHeight,
        showOutput, fullscreen};
}

void drawCompilationConsole(const CompilationConsoleLayout& layout, const ImVec2 origin, const float width,
    float& fraction, std::string& text, ImFont* font)
{
    if (!layout.showOutput)
        return;
    const ImVec2 splitterPos {origin.x, origin.y + layout.contentHeight};
    ImGui::SetCursorScreenPos(splitterPos);
    ImGui::InvisibleButton("Output splitter", {width, layout.splitterHeight});
    const auto hovered = ImGui::IsItemHovered();
    const auto active = ImGui::IsItemActive();
    if (hovered || active)
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (active)
        fraction = std::clamp(layout.outputHeight - ImGui::GetIO().MouseDelta.y,
            layout.minimumPaneHeight, layout.splitHeight - layout.minimumPaneHeight) / layout.splitHeight;
    const auto color = ImGui::GetColorU32(active ? ImGuiCol_SeparatorActive :
        hovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
    const auto splitterY = splitterPos.y + layout.splitterHeight * 0.5f;
    ImGui::GetWindowDrawList()->AddLine({splitterPos.x, splitterY}, {splitterPos.x + width, splitterY}, color);
    ImGui::SetCursorScreenPos({origin.x, origin.y + layout.bodyHeight - layout.outputHeight});
    ImGui::PushFont(font);
    ImGui::InputTextMultiline("##Compilation output", text.data(), text.size() + 1,
        {width, layout.outputHeight}, ImGuiInputTextFlags_ReadOnly);
    ImGui::PopFont();
}

void drawCompilationOutputButton(App::CompilationOutput& output)
{
    const auto size = ImGui::GetFrameHeight();
    if (output.open)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const auto pressed = ImGui::Button("##output", {size, size});
    if (output.open)
        ImGui::PopStyleColor();
    ImGui::SetItemTooltip("Toggle compilation output");
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const auto unit = size / 24.0f;
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    auto* draw = ImGui::GetWindowDrawList();
    assert(draw != nullptr);
    const auto point = [&](const float x, const float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
    draw->AddLine(point(-7, -5), point(-1, 0), color, 1.6f * unit);
    draw->AddLine(point(-1, 0), point(-7, 5), color, 1.6f * unit);
    draw->AddLine(point(1, 5), point(8, 5), color, 1.6f * unit);
    if (pressed)
        output.open = !output.open;
}

void drawCompilationErrorButton(const char* label, App::CompilationOutput& output)
{
    if (ImGui::Button(label))
        output.open = true;
}
}
