#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>

#include <imgui.h>

#include "ChannelLayout.hpp"
#include "ChannelPicker.hpp"
#include "Workspace.hpp"

#include <imgui_stdlib.h>


namespace Ftoy::Ui
{

static std::array<int, 2> drawPreview(const ImVec2 size, const WorkspaceFrame& frame)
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
    const App::PreviewInput input {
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

WorkspaceShortcuts getWorkspaceShortcuts()
{
    return {ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N),
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O),
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S),
        ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_Enter) ||
            ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_KeypadEnter),
        ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_UpArrow),
        ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_M),
        ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_DownArrow),
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)};
}

static bool themeButton(const bool lightTheme)
{
    const auto size = ImGui::GetFrameHeight();
    const auto pressed = ImGui::Button("##theme", {size, size});
    ImGui::SetItemTooltip("Toggle dark / light theme");
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const auto unit = size / 24.0f;
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    auto* draw = ImGui::GetWindowDrawList();
    assert(draw != nullptr);
    if (lightTheme)
    {
        constexpr auto pi = 3.14159265359f;
        draw->PathArcTo(center, 7.0f * unit, pi * 0.5f, pi * 1.5f, 16);
        draw->PathBezierCubicCurveTo({center.x - 2.0f * unit, center.y - 4.0f * unit},
            {center.x - 2.0f * unit, center.y + 4.0f * unit}, {center.x, center.y + 7.0f * unit});
        draw->PathFillConcave(color);
    }
    else
    {
        draw->AddCircleFilled(center, 4.0f * unit, color);
        constexpr auto pi = 3.14159265359f;
        for (auto i = 0; i < 8; ++i)
        {
            const auto angle = static_cast<float>(i) * pi / 4.0f;
            const auto x = std::cos(angle);
            const auto y = std::sin(angle);
            draw->AddLine({center.x + x * 6.0f * unit, center.y + y * 6.0f * unit},
                {center.x + x * 8.0f * unit, center.y + y * 8.0f * unit}, color, 1.5f * unit);
        }
    }
    return pressed;
}

static bool outputButton(const bool open)
{
    const auto size = ImGui::GetFrameHeight();
    if (open)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const auto pressed = ImGui::Button("##output", {size, size});
    if (open)
        ImGui::PopStyleColor();
    ImGui::SetItemTooltip("Toggle compilation output");
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const auto unit = size / 24.0f;
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    auto* draw = ImGui::GetWindowDrawList();
    const auto point = [&](float x, float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
    draw->AddLine(point(-7, -5), point(-1, 0), color, 1.6f * unit);
    draw->AddLine(point(-1, 0), point(-7, 5), color, 1.6f * unit);
    draw->AddLine(point(1, 5), point(8, 5), color, 1.6f * unit);
    return pressed;
}

void Workspace::drawFrame(WorkspaceFrame& frame)
{
    auto& pendingAction = frame.actions.pendingAction;
    auto& confirmedAction = frame.actions.confirmedAction;
    auto& confirmAction = frame.actions.confirmAction;
    auto& showConfirm = frame.actions.showConfirm;
    auto& showError = frame.actions.showError;
    auto& projectErrorOpen = frame.actions.projectErrorOpen;
    const auto& projectError = frame.projectError;
    const auto& fullscreen = frame.fullscreen;
    const auto& save = frame.save;
    const auto* viewport = ImGui::GetMainViewport();
    assert(viewport != nullptr);
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    const float horizontalMargin = std::clamp(viewport->WorkSize.x * 0.014f, 16.0f, 26.0f);
    const float verticalMargin = std::clamp(viewport->WorkSize.y * 0.018f, 16.0f, 26.0f);
    const float columnGap = std::clamp(viewport->WorkSize.x * 0.017f, 20.0f, 32.0f);
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding, fullscreen ? ImVec2(0, 0) : ImVec2(horizontalMargin, verticalMargin));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, fullscreen ? 0.0f : ImGui::GetStyle().WindowBorderSize);
    if (fullscreen)
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
    constexpr auto windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("Fragmentoy", nullptr, windowFlags | (fullscreen ? 0 : ImGuiWindowFlags_MenuBar));
    if (fullscreen)
        ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New", "Ctrl+N"))
                pendingAction = ProjectAction::New;
            if (ImGui::MenuItem("Open...", "Ctrl+O"))
                pendingAction = ProjectAction::Open;
            if (ImGui::MenuItem("Save", "Ctrl+S"))
                save(false);
            if (ImGui::MenuItem("Save As..."))
                save(true);
            ImGui::Separator();
            if (ImGui::MenuItem("Load external changes", nullptr, frame.loadExternalChanges))
                frame.setLoadExternalChanges(!frame.loadExternalChanges);
            ImGui::Separator();
            if (ImGui::MenuItem("Exit"))
                pendingAction = ProjectAction::Close;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Tools"))
        {
            const auto enabled = frame.mcpStatus == McpStatus::Enabled;
            if (ImGui::MenuItem("Enable MCP server", nullptr, enabled, frame.mcpStatus != McpStatus::Stopping))
                frame.setMcpEnabled(!enabled);
            if (ImGui::MenuItem("Enable Browser Bridge", nullptr, frame.browserBridgeEnabled))
                frame.setBrowserBridgeEnabled(!frame.browserBridgeEnabled);
            ImGui::Separator();
            if (ImGui::MenuItem("Enable get_app_image", nullptr, frame.appImageEnabled))
                frame.setAppImageEnabled(!frame.appImageEnabled);
            ImGui::Separator();
            if (ImGui::MenuItem("Enable SPIR-V compilation", nullptr, frame.spirvEnabled, frame.spirvSupported))
                frame.setSpirvEnabled(!frame.spirvEnabled);
            if (ImGui::BeginMenu("SPIR-V Options", frame.spirvSupported && frame.spirvEnabled))
            {
                using Render::SpirvOptimization;
                if (ImGui::MenuItem("Optimize conservative", nullptr, frame.spirvOptimization == SpirvOptimization::Conservative))
                    frame.setSpirvOptimization(SpirvOptimization::Conservative);
                if (ImGui::MenuItem("Optimize performance", nullptr, frame.spirvOptimization == SpirvOptimization::Performance))
                    frame.setSpirvOptimization(SpirvOptimization::Performance);
                if (ImGui::MenuItem("Optimize size", nullptr, frame.spirvOptimization == SpirvOptimization::Size))
                    frame.setSpirvOptimization(SpirvOptimization::Size);
                ImGui::Separator();
                if (ImGui::MenuItem("Don't inline", nullptr, frame.spirvDontInline))
                    frame.setSpirvDontInline(!frame.spirvDontInline);
                if (ImGui::MenuItem("Don't unroll", nullptr, frame.spirvDontUnroll))
                    frame.setSpirvDontUnroll(!frame.spirvDontUnroll);
                ImGui::Separator();
                if (ImGui::MenuItem("Always save intermediates", nullptr, frame.alwaysSaveIntermediates))
                    frame.setAlwaysSaveIntermediates(!frame.alwaysSaveIntermediates);
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }
    if (showConfirm)
    {
        ImGui::OpenPopup("Unsaved changes");
        showConfirm = false;
    }
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(confirmAction == ProjectAction::BrowserImport
            ? "An incoming project will replace the current project. Save it first?"
            : "Save changes to the current project?");
        if (ImGui::Button("Save"))
        {
            if (confirmAction == ProjectAction::BrowserImport)
            {
                frame.actions.browserImportChoice = App::BrowserImportChoice::Save;
                confirmAction = ProjectAction::None;
                ImGui::CloseCurrentPopup();
            }
            else if (save(false))
            {
                confirmedAction = confirmAction;
                confirmAction = ProjectAction::None;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard"))
        {
            if (confirmAction == ProjectAction::BrowserImport)
                frame.actions.browserImportChoice = App::BrowserImportChoice::Discard;
            else
                confirmedAction = confirmAction;
            confirmAction = ProjectAction::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            if (confirmAction == ProjectAction::BrowserImport)
                frame.actions.browserImportChoice = App::BrowserImportChoice::Cancel;
            confirmAction = ProjectAction::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (frame.actions.showExternalChanges)
    {
        ImGui::OpenPopup("External project changes");
        frame.actions.showExternalChanges = false;
    }
    if (ImGui::BeginPopupModal("External project changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (!frame.actions.externalChangeActive)
        {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        else
        {
            ImGui::TextUnformatted("Load changes from the following files?");
            for (const auto& file : frame.actions.externalChangeFiles)
                ImGui::TextUnformatted(file.c_str());
            if (frame.actions.externalChangeConflict)
                ImGui::TextWrapped("Loading these changes will discard conflicting unsaved changes.");
            if (ImGui::Button("No"))
            {
                frame.actions.externalChangeDecision = ExternalChangeDecision::No;
                frame.actions.externalChangeActive = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Yes"))
            {
                frame.actions.externalChangeDecision = ExternalChangeDecision::Yes;
                frame.actions.externalChangeActive = false;
                ImGui::CloseCurrentPopup();
            }
            if (frame.actions.externalChangeAllowAlways)
            {
                ImGui::SameLine();
                if (ImGui::Button("Always load"))
                {
                    frame.actions.externalChangeDecision = ExternalChangeDecision::AlwaysLoad;
                    frame.actions.externalChangeActive = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }
    if (showError)
    {
        ImGui::OpenPopup("Application error");
        showError = false;
    }
    const float projectErrorWidth = std::max(1.0f, std::min(540.0f, viewport->WorkSize.x - horizontalMargin * 2));
    ImGui::SetNextWindowSizeConstraints({projectErrorWidth, 0}, {projectErrorWidth, viewport->WorkSize.y * 0.65f});
    ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Application error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("%s", projectError.c_str());
        if (ImGui::Button("OK"))
        {
            projectErrorOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    const auto available = ImGui::GetContentRegionAvail();
    channelDragStarted = false;
    if (fullscreen)
    {
        advanceChannelDrag(channelDrag, false, ImGui::IsMouseDown(ImGuiMouseButton_Left), true, std::nullopt);
        const float previewWidth = std::max(0.0f, std::min(available.x, available.y * 16.0f / 9.0f));
        const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
        const auto origin = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({origin.x + (available.x - size.x) * 0.5f, origin.y + (available.y - size.y) * 0.5f});
        drawPreview(size, frame);
        ImGui::End();
        return;
    }
    const auto statusHeight = std::min(std::max(0.0f, available.y), ImGui::GetFrameHeight());
    const auto gap = std::min(ImGui::GetStyle().ItemSpacing.y, std::max(0.0f, available.y - statusHeight));
    const auto bodyHeight = std::max(0.0f, available.y - statusHeight - gap);
    const auto outputSplitterHeight = std::max(6.0f, gap);
    const auto splitHeight = bodyHeight - outputSplitterHeight;
    const auto minimumPaneHeight = 2.0f * ImGui::GetFrameHeight();
    const bool showOutput = frame.compilationOutput.open && available.x >= 3.0f &&
        splitHeight >= 2.0f * minimumPaneHeight;
    const auto outputHeight = showOutput
        ? std::clamp(splitHeight * outputFraction, minimumPaneHeight, splitHeight - minimumPaneHeight) : 0.0f;
    const auto contentHeight = showOutput ? splitHeight - outputHeight : bodyHeight;
    const auto contentOrigin = ImGui::GetCursorScreenPos();
    if (contentHeight >= 1.0f && available.x >= 3.0f)
    {
        ImGui::BeginChild("Workspace content", {0, contentHeight}, ImGuiChildFlags_None,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const auto contentAvailable = ImGui::GetContentRegionAvail();
        const auto actualGap = std::min(columnGap, contentAvailable.x - 2.0f);
        const float panelWidth = contentAvailable.x - actualGap;
        const float minimumWidth = std::min(160.0f, panelWidth * 0.5f);
        const float previewWidth = std::clamp(std::floor(panelWidth * previewFraction),
            minimumWidth, panelWidth - minimumWidth);
        // Resolve tab changes before either channel slot, but render the preview before channel thumbnails.
        const auto columnOrigin = ImGui::GetCursorScreenPos();
        const auto editorWidth = panelWidth - previewWidth;
        ImGui::SetCursorScreenPos({columnOrigin.x + previewWidth + actualGap, columnOrigin.y});
        drawEditorColumn(frame, editorWidth, true);
        ImGui::SetCursorScreenPos(columnOrigin);
        drawPreviewColumn(frame, previewWidth);
        ImGui::SameLine(0, 0);
        const ImVec2 splitterPos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("Panel splitter", {actualGap, std::max(1.0f, contentAvailable.y)});
        const bool splitterHovered = ImGui::IsItemHovered();
        const bool splitterActive = ImGui::IsItemActive();
        if (splitterHovered || splitterActive)
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (splitterActive && panelWidth > 0.0f)
            previewFraction = std::clamp((previewWidth + ImGui::GetIO().MouseDelta.x) / panelWidth,
                minimumWidth / panelWidth, 1.0f - minimumWidth / panelWidth);
        const ImU32 splitterColor = ImGui::GetColorU32(splitterActive ? ImGuiCol_SeparatorActive :
            splitterHovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
        ImGui::GetWindowDrawList()->AddLine({splitterPos.x + actualGap * 0.5f, splitterPos.y},
            {splitterPos.x + actualGap * 0.5f, splitterPos.y + contentAvailable.y}, splitterColor);
        ImGui::SameLine(0, 0);
        drawEditorColumn(frame, editorWidth, false);
        const auto mouse = ImGui::GetIO().MousePos;
        const auto insideY = mouse.y >= columnOrigin.y && mouse.y < columnOrigin.y + contentAvailable.y;
        const auto insideLeft = insideY && mouse.x >= columnOrigin.x && mouse.x < columnOrigin.x + previewWidth;
        const auto editorX = columnOrigin.x + previewWidth + actualGap;
        const auto insideRight = insideY && mouse.x >= editorX && mouse.x < editorX + editorWidth;
        const auto popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        const auto cancel = !frame.focused || selected == Project::SourceId::Common || popupOpen || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        const auto target = insideLeft ? std::optional{ChannelDock::Left} :
            insideRight ? std::optional{ChannelDock::Right} : std::nullopt;
        const auto moved = advanceChannelDrag(channelDrag, channelDragStarted,
            ImGui::IsMouseDown(ImGuiMouseButton_Left), cancel, target);
        if (channelDrag.active && target && !cancel)
        {
            const auto left = *target == ChannelDock::Left;
            const auto x = left ? columnOrigin.x : editorX;
            const auto width = left ? previewWidth : editorWidth;
            const auto y = std::clamp(channelSlots[left ? 0 : 1].y, columnOrigin.y,
                columnOrigin.y + contentAvailable.y - 1.0f);
            auto* draw = ImGui::GetForegroundDrawList();
            assert(draw != nullptr);
            const auto color = ImGui::GetColorU32(ImGuiCol_DragDropTarget);
            draw->AddRect({x, columnOrigin.y}, {x + width, columnOrigin.y + contentAvailable.y}, color, 0.0f, 0, 2.0f);
            draw->AddLine({x + 3.0f, y}, {x + width - 3.0f, y}, color, 3.0f);
        }
        // Both columns have finished drawing before a drop changes the host.
        if (moved)
            channelDock = *moved;
        ImGui::EndChild();
    }
    else
        advanceChannelDrag(channelDrag, false, ImGui::IsMouseDown(ImGuiMouseButton_Left), true, std::nullopt);
    if (showOutput)
    {
        const ImVec2 splitterPos {contentOrigin.x, contentOrigin.y + contentHeight};
        ImGui::SetCursorScreenPos(splitterPos);
        ImGui::InvisibleButton("Output splitter", {available.x, outputSplitterHeight});
        const bool splitterHovered = ImGui::IsItemHovered();
        const bool splitterActive = ImGui::IsItemActive();
        if (splitterHovered || splitterActive)
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (splitterActive)
            outputFraction = std::clamp(outputHeight - ImGui::GetIO().MouseDelta.y,
                minimumPaneHeight, splitHeight - minimumPaneHeight) / splitHeight;
        const ImU32 splitterColor = ImGui::GetColorU32(splitterActive ? ImGuiCol_SeparatorActive :
            splitterHovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
        const auto splitterY = splitterPos.y + outputSplitterHeight * 0.5f;
        ImGui::GetWindowDrawList()->AddLine({splitterPos.x, splitterY},
            {splitterPos.x + available.x, splitterY}, splitterColor);
        ImGui::SetCursorScreenPos({contentOrigin.x, contentOrigin.y + bodyHeight - outputHeight});
        ImGui::PushFont(codeFont);
        auto& text = frame.compilationOutput.text;
        ImGui::InputTextMultiline("##Compilation output", text.data(), text.size() + 1,
            {available.x, outputHeight}, ImGuiInputTextFlags_ReadOnly);
        ImGui::PopFont();
    }
    if (statusHeight >= 1.0f && available.x >= 1.0f)
    {
        ImGui::SetCursorScreenPos({contentOrigin.x, contentOrigin.y + available.y - statusHeight});
        ImGui::BeginChild("Workspace status", {0, statusHeight}, ImGuiChildFlags_None,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const auto origin = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(origin, {origin.x + available.x, origin.y},
            ImGui::GetColorU32(ImGuiCol_Separator));
        if (themeButton(lightTheme))
        {
            lightTheme = !lightTheme;
            if (lightTheme)
                ImGui::StyleColorsLight();
            else
                ImGui::StyleColorsDark();
            const auto& palette = lightTheme ? TextEditor::GetLightPalette() : TextEditor::GetDarkPalette();
            for (auto& editor : editors)
                editor.SetPalette(palette);
        }
        ImGui::SameLine();
        if (outputButton(frame.compilationOutput.open))
            frame.compilationOutput.open = !frame.compilationOutput.open;
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
        ImGui::AlignTextToFramePadding();
        if (frame.mcpStatus == McpStatus::Disabled)
            ImGui::TextDisabled("MCP: Disabled");
        else if (frame.mcpStatus == McpStatus::Stopping)
            ImGui::TextDisabled("MCP: Stopping");
        else if (frame.mcpStatus == McpStatus::Failed)
        {
            ImGui::TextColored({1.0f, 0.35f, 0.35f, 1.0f}, "MCP: Failed to start");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Check FRAGMENTOY_MCP_TOKEN and the configured port. See stderr for details.");
        }
        else
            ImGui::Text("MCP: Enabled — 127.0.0.1:%d", frame.mcpPort);
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
        ImGui::AlignTextToFramePadding();
        if (frame.browserBridgeEnabled)
            ImGui::TextUnformatted("Browser Bridge: Enabled");
        else
            ImGui::TextDisabled("Browser Bridge: Disabled");
        ImGui::EndChild();
    }
    ImGui::End();
}

namespace
{
enum class PlaybackIcon : uint8_t
{
    Restart,
    Play,
    Pause,
    Record,
    Sound,
    Muted,
    Fullscreen
};
}

static bool playbackButton(const char* label, const PlaybackIcon icon, float size)
{
    ImGui::PushID(label);
    const bool pressed = ImGui::Button("##icon", {size, size});
    ImGui::SetItemTooltip("%s", label);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float unit = size / 24.0f;
    const auto point = [&](const float x, const float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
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
    case PlaybackIcon::Muted:
    {
        draw->AddRectFilled(point(-8, -2), point(-5, 2), color);
        draw->AddQuadFilled(point(-5, -2), point(0, -6), point(0, 6), point(-5, 2), color);
        if (icon == PlaybackIcon::Muted)
        {
            draw->AddLine(point(2, -4), point(8, 4), color, 1.8f * unit);
            draw->AddLine(point(8, -4), point(2, 4), color, 1.8f * unit);
        }
        else for (const float offset : {0.0f, 3.0f})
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

bool playIconButton(const char* label, const float size)
{
    return playbackButton(label, PlaybackIcon::Play, size);
}

static void editMetadataField(
    const char* label,
    const char* placeholder,
    std::string& value,
    const bool multiline,
    const bool showLabel = true)
{
    ImGui::PushID(label);
    ImGui::BeginGroup();
    if (showLabel)
    {
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
    }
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


ImVec2 channelCardSize(const float width)
{
    const auto& style = ImGui::GetStyle();
    const auto layout = channelLayout(width, style.ItemSpacing.x, style.ItemSpacing.y, ImGui::GetTextLineHeight());
    return {layout.cardWidth, layout.cardHeight};
}

float channelPanelHeight(const float width)
{
    const auto& style = ImGui::GetStyle();
    return channelLayout(width, style.ItemSpacing.x, style.ItemSpacing.y, ImGui::GetTextLineHeight()).panelHeight +
        ImGui::GetFrameHeight() * 0.5f + style.ItemSpacing.y;
}

void Workspace::drawChannelPanel(const WorkspaceFrame& frame)
{
    if (selected == Project::SourceId::Common)
        return;
    const auto handleHeight = ImGui::GetFrameHeight() * 0.5f;
    ImGui::PushFont(nullptr, ImGui::GetFontSize() * 0.6f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {ImGui::GetStyle().FramePadding.x, 0.0f});
    ImGui::Button("<===========>", {0, handleHeight});
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::SetItemTooltip("Drag channels to the other column");
    channelDragStarted = ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
    auto* pass = project.getPass(selected);
    assert(pass != nullptr);
    drawChannelCards(pass->channels, project, selected, frame, channelCardSize(ImGui::GetContentRegionAvail().x));
}

void Workspace::drawPreviewColumn(const WorkspaceFrame& frame, const float columnWidth)
{
    ImGui::BeginChild("Preview column", {columnWidth, 0});
    const auto content = ImGui::GetContentRegionAvail();
    const auto descriptionWidth = std::max(1.0f, content.x);
    const auto descriptionHeight = project.metadata.description.empty() ? ImGui::GetTextLineHeight() :
        ImGui::CalcTextSize(project.metadata.description.c_str(), nullptr, false, descriptionWidth).y;
    const auto wrappedExtra = std::max(0.0f, descriptionHeight - ImGui::GetTextLineHeight());
    const auto channelsHeight = channelDock == ChannelDock::Left && selected != Project::SourceId::Common ?
        channelPanelHeight(content.x) + ImGui::GetStyle().ItemSpacing.y : 0.0f;
    constexpr float titleFontSize = 18.0f;
    ImGui::PushFont(frame.titleFont, titleFontSize);
    const auto titleHeight = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PopFont();
    const auto hasAuthor = !project.metadata.author.empty();
    const auto hasDate = !project.metadata.createdDate.empty();
    const auto attributionHeight = hasAuthor || hasDate ? ImGui::GetTextLineHeightWithSpacing() : 0.0f;
    const float metadataHeight = ImGui::GetTextLineHeightWithSpacing() * 2.0f + titleHeight +
        attributionHeight + 35.0f + wrappedExtra + channelsHeight;
    const float previewWidth = std::max(0.0f, std::min(content.x, (content.y - metadataHeight) * 16.0f / 9.0f));
    const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
    const auto [width, height] = drawPreview(size, frame);
    const float buttonSize = std::max(24.0f, ImGui::GetFrameHeight());
    if (playbackButton("Reset time (Alt + Down)", PlaybackIcon::Restart, buttonSize))
        frame.restart();
    ImGui::SameLine();
    if (playbackButton(
        frame.paused ? "Play (Alt + Up)" : "Pause (Alt + Up)", frame.paused ? PlaybackIcon::Play : PlaybackIcon::Pause, buttonSize))
        frame.togglePause();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%.2f s", frame.playbackFrame.time);
    const auto metricSpacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    ImGui::SameLine(0.0f, metricSpacing);
    ImGui::AlignTextToFramePadding();
    const auto milliseconds = frame.getGpuFrameTimeMs();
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
    ImGui::SameLine(0.0f, metricSpacing);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%d x %d", width, height);
    ImGui::SameLine();
    const float actionWidth = buttonSize * 3 + ImGui::GetStyle().ItemSpacing.x * 2;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - actionWidth));
    playbackButton("Record (NOT IMPLEMENTED YET)", PlaybackIcon::Record, buttonSize);
    ImGui::SameLine();
    if (playbackButton(frame.muted ? "Unmute (Alt + M)" : "Mute (Alt + M)",
        frame.muted ? PlaybackIcon::Muted : PlaybackIcon::Sound, buttonSize))
        frame.toggleMute();
    ImGui::SameLine();
    if (playbackButton("Fullscreen", PlaybackIcon::Fullscreen, buttonSize))
        frame.toggleFullscreen = true;
    ImGui::Spacing();
    ImGui::PushFont(frame.titleFont, titleFontSize);
    editMetadataField("Title", "Untitled", project.metadata.title, false, false);
    ImGui::PopFont();
    if (hasAuthor)
    {
        ImGui::TextUnformatted("Created by");
        ImGui::SameLine();
        const auto url = "https://www.shadertoy.com/user/" + project.metadata.author;
        ImGui::TextLinkOpenURL(project.metadata.author.c_str(), url.c_str());
    }
    if (hasDate)
    {
        if (hasAuthor)
        {
            ImGui::SameLine();
            ImGui::Text("in %s", project.metadata.createdDate.c_str());
        }
        else
            ImGui::Text("Created in %s", project.metadata.createdDate.c_str());
    }
    editMetadataField("Description", "Add description", project.metadata.description, true, false);
    channelSlots[0] = ImGui::GetCursorScreenPos();
    if (channelDock == ChannelDock::Left)
        drawChannelPanel(frame);
    ImGui::EndChild();
}


} // namespace Ftoy::Ui
