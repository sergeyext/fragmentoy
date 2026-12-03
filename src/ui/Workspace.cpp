#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>

#include <imgui.h>

#include "project/ProjectPaths.hpp"

#include "Workspace.hpp"


namespace ui
{
WorkspaceShortcuts getWorkspaceShortcuts()
{
    return {ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O),
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S),
        ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_Enter) ||
            ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_KeypadEnter),
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)};
}

void drawSaveFlash(const double remaining)
{
    if (remaining <= 0)
        return;
    const auto* viewport = ImGui::GetMainViewport();
    assert(viewport != nullptr);
    const auto alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
    auto* draw = ImGui::GetForegroundDrawList();
    assert(draw != nullptr);
    draw->AddRect(viewport->Pos,
        {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y},
        IM_COL32(50, 135, 255, alpha),
        0.0f,
        5.0f);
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
    const auto& projectPath = frame.projectPath;
    const auto& fullscreen = frame.fullscreen;
    auto& save = frame.save;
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
    const auto windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("Fragmentoy", nullptr, windowFlags | (fullscreen ? 0 : ImGuiWindowFlags_MenuBar));
    if (fullscreen)
        ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New"))
                pendingAction = ProjectAction::New;
            if (ImGui::MenuItem("Open...", "Ctrl+O"))
                pendingAction = ProjectAction::Open;
            if (ImGui::MenuItem("Save", "Ctrl+S"))
                save(false);
            if (ImGui::MenuItem("Save As..."))
                save(true);
            ImGui::EndMenu();
        }
        const auto name = projectPath.empty() ? std::string("Untitled") : project::pathUtf8(projectPath.filename());
        ImGui::Text("%s%s", name.c_str(), !frame.isDirty() ? "" : " *");
        ImGui::EndMenuBar();
    }
    if (showConfirm)
    {
        ImGui::OpenPopup("Unsaved changes");
        showConfirm = false;
    }
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Save changes to the current project?");
        if (ImGui::Button("Save"))
        {
            if (save(false))
            {
                confirmedAction = confirmAction;
                confirmAction = ProjectAction::None;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard"))
        {
            confirmedAction = confirmAction;
            confirmAction = ProjectAction::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            confirmAction = ProjectAction::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (showError)
    {
        ImGui::OpenPopup("Project error");
        showError = false;
    }
    const float projectErrorWidth = std::max(1.0f, std::min(540.0f, viewport->WorkSize.x - horizontalMargin * 2));
    ImGui::SetNextWindowSizeConstraints({projectErrorWidth, 0}, {projectErrorWidth, viewport->WorkSize.y * 0.65f});
    ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Project error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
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
    if (fullscreen)
    {
        const float previewWidth = std::max(0.0f, std::min(available.x, available.y * 16.0f / 9.0f));
        const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
        const auto origin = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({origin.x + (available.x - size.x) * 0.5f, origin.y + (available.y - size.y) * 0.5f});
        drawPreview(size, frame);
        ImGui::End();
        return;
    }
    drawPreviewColumn(frame, std::floor((available.x - columnGap) * 0.5f));
    ImGui::SameLine(0, columnGap);

    drawEditorColumn(frame, viewport, horizontalMargin);
    ImGui::End();
}

} // namespace ui
