#include <algorithm>
#include <cassert>
#include <string>

#include <imgui.h>

#include "app/ProjectSession.hpp"

#include "ChannelPicker.hpp"
#include "Workspace.hpp"


namespace ui
{
Workspace::Workspace(project::Project& authoredProject, ImFont* editorFont)
    : project(authoredProject), codeFont(editorFont)
{
    assert(codeFont != nullptr);
    for (int i = 0; i < 6; ++i)
    {
        auto& editor = editors[i];
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetPalette(TextEditor::GetDarkPalette());
        editor.SetShowWhitespacesEnabled(false);
        editor.SetTransactionCallback(
            [this, i](const auto&)
            {
                if (i == 0)
                    project.image.source = editors[i].GetText();
                else if (i == 5 && project.common)
                    *project.common = editors[i].GetText();
                else if (i >= 1 && i <= 4 && project.buffers[i - 1])
                    project.buffers[i - 1]->source = editors[i].GetText();
            });
    }
    resetEditors();
    requestedTab = -1;
}

void Workspace::resetEditors()
{
    editors[0].SetText(project.image.source);
    for (int i = 0; i < 4; ++i)
        editors[i + 1].SetText(project.buffers[i] ? project.buffers[i]->source : "");
    editors[5].SetText(project.common ? *project.common : "");
    selected = 0;
    requestedTab = 0;
}

void Workspace::drawEditorColumn(WorkspaceFrame& frame, const ImGuiViewport* viewport, const float horizontalMargin)
{
    assert(viewport != nullptr);
    auto& compilePending = frame.compilePending;
    const auto& compileFlashUntil = frame.compileFlashUntil;
    const auto& compileFlashSuccess = frame.compileFlashSuccess;
    const auto& diagnostic = frame.diagnostic;
    ImGui::BeginChild("Editor column", {0, 0});
    if (ImGui::BeginTabBar("Passes"))
    {
        if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Leading))
            ImGui::OpenPopup("Add pass");
        if (ImGui::BeginPopup("Add pass"))
        {
            if (!project.common && ImGui::MenuItem("Common"))
            {
                project.common.emplace();
                editors[5].SetText("");
                requestedTab = 5;
            }
            for (int i = 0; i < 4; ++i)
            {
                const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                if (!project.buffers[i] && ImGui::MenuItem(label.c_str()))
                {
                    project.buffers[i].emplace();
                    project.buffers[i]->source = std::string(app::defaultBufferSource());
                    editors[i + 1].SetText(app::defaultBufferSource());
                    requestedTab = i + 1;
                    compilePending = true;
                }
            }
            ImGui::EndPopup();
        }
        if (ImGui::BeginTabItem("Image", nullptr, requestedTab == 0 ? ImGuiTabItemFlags_SetSelected : 0))
        {
            selected = 0;
            ImGui::EndTabItem();
        }
        for (int i = 0; i < 4; ++i)
        {
            if (!project.buffers[i])
                continue;
            bool openTab = true;
            const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
            if (ImGui::BeginTabItem(label.c_str(), &openTab, requestedTab == i + 1 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = i + 1;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                project.buffers[i].reset();
                auto clearReferences = [i](project::ProjectPass& pass)
                {
                    for (auto& channel : pass.channels)
                        if (channel.source == project::ChannelSource::Buffer && channel.buffer == i)
                        {
                            channel.source = project::ChannelSource::None;
                            channel.buffer = -1;
                        }
                };
                clearReferences(project.image);
                for (auto& pass : project.buffers)
                    if (pass)
                        clearReferences(*pass);
                if (selected == i + 1)
                {
                    selected = 0;
                    requestedTab = 0;
                }
                compilePending = true;
            }
        }
        if (project.common)
        {
            bool openTab = true;
            if (ImGui::BeginTabItem("Common", &openTab, requestedTab == 5 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = 5;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                project.common.reset();
                if (selected == 5)
                {
                    selected = 0;
                    requestedTab = 0;
                }
                compilePending = true;
            }
        }
        ImGui::EndTabBar();
        if (requestedTab == selected)
            requestedTab = -1;
    }
    if (ImGui::CollapsingHeader("Shader Inputs"))
        ImGui::TextWrapped("iResolution  iTime  iTimeDelta  iFrame  iFrameRate  iMouse  iDate  "
                           "iSampleRate  iChannelTime  iChannelResolution  iChannel0-3");
    const auto& style = ImGui::GetStyle();
    const float cardWidth = std::max(24.0f, (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x * 3.0f) / 4.0f);
    const ImVec2 cardSize(cardWidth, std::clamp(cardWidth * 0.56f, 50.0f, 110.0f));
    const float cardHeight = selected == 5 ? 0.0f : cardSize.y + ImGui::GetTextLineHeight() + style.ItemSpacing.y;
    const float footerHeight = cardHeight + ImGui::GetFrameHeight() + style.ItemSpacing.y * 2.0f;
    const float editorHeight = std::max(60.0f, ImGui::GetContentRegionAvail().y - footerHeight);
    ImGui::PushFont(codeFont, codeFontSize);
    ImGui::PushID(selected);
    editors[selected].Render("Shader editor", {0, editorHeight}, ImGuiChildFlags_Borders);
    const ImVec2 editorMin = ImGui::GetItemRectMin();
    const ImVec2 editorMax = ImGui::GetItemRectMax();
    if (const double remaining = compileFlashUntil - frame.now(); remaining > 0)
    {
        const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
        const ImU32 color = compileFlashSuccess ? IM_COL32(40, 235, 110, alpha) : IM_COL32(255, 65, 70, alpha);
        auto* draw = ImGui::GetForegroundDrawList();
        assert(draw != nullptr);
        draw->AddRect(editorMin, editorMax, color, 0.0f, 4.0f);
    }
    ImGui::PopID();
    ImGui::PopFont();
    if (ImGui::Button("Compile"))
        compilePending = true;
    ImGui::SameLine();
    if (diagnostic.empty())
        ImGui::TextUnformatted("Compiled");
    else if (ImGui::Button("Compilation errors"))
        ImGui::OpenPopup("Diagnostics");
    ImGui::SameLine();
    ImGui::Text("%zu chars", editors[selected].GetText().size());
    const float diagnosticWidth = std::max(1.0f, std::min(720.0f, viewport->WorkSize.x - 2.0f * horizontalMargin));
    const float diagnosticHeight = std::max(1.0f, viewport->WorkSize.y * 0.65f);
    ImGui::SetNextWindowSizeConstraints({diagnosticWidth, 0.0f}, {diagnosticWidth, diagnosticHeight});
    if (ImGui::BeginPopup("Diagnostics"))
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(diagnostic.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (selected != 5)
    {
        auto& pass = selected == 0 ? project.image : *project.buffers[selected - 1];
        drawChannelCards(pass.channels, project, frame, cardSize);
    }
    ImGui::EndChild();
}

} // namespace ui
