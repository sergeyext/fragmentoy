#include <algorithm>
#include <cassert>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "app/ProjectOperations.hpp"
#include "git/LineDiff.hpp"

#include "ChannelPicker.hpp"
#include "GutterGeometry.hpp"
#include "Workspace.hpp"


namespace ui
{
static render::ShaderSource shaderSourceForTab(const int tab)
{
    switch (tab)
    {
    case 1: return render::ShaderSource::BufferA;
    case 2: return render::ShaderSource::BufferB;
    case 3: return render::ShaderSource::BufferC;
    case 4: return render::ShaderSource::BufferD;
    case 5: return render::ShaderSource::Common;
    case 6: return render::ShaderSource::CubeA;
    case 7: return render::ShaderSource::Sound;
    default: return render::ShaderSource::Image;
    }
}

Workspace::Workspace(project::Project& authoredProject, ImFont* editorFont, std::string bufferSource,
    std::string cubeSource, std::string soundSource,
    std::function<void(int, const std::string&)> onSourceEdit)
    : project(authoredProject), defaultBufferSource(std::move(bufferSource)), defaultCubeSource(std::move(cubeSource)),
      defaultSoundSource(std::move(soundSource)),
      onSourceEdit(std::move(onSourceEdit)), codeFont(editorFont)
{
    assert(codeFont != nullptr);
    for (int i = 0; i < 8; ++i)
    {
        auto& editor = editors[i];
        auto keyMappings = editor.GetKeyMappings();
        keyMappings.deleteMapping(ImGuiMod_Alt | ImGuiKey_UpArrow);
        keyMappings.deleteMapping(ImGuiMod_Alt | ImGuiKey_DownArrow);
        editor.SetKeyMappings(keyMappings);
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetPalette(TextEditor::GetDarkPalette());
        editor.SetShowWhitespacesEnabled(false);
        editor.SetTransactionCallback(
            [this, i](const auto&)
            {
                sourceChanged = true;
                const std::string* text = nullptr;
                if (i == 0)
                {
                    project.image.source = editors[i].GetText();
                    text = &project.image.source;
                }
                else if (i == 5 && project.common)
                {
                    *project.common = editors[i].GetText();
                    text = &*project.common;
                }
                else if (i >= 1 && i <= 4 && project.buffers[i - 1])
                {
                    project.buffers[i - 1]->source = editors[i].GetText();
                    text = &project.buffers[i - 1]->source;
                }
                else if (i == 6 && project.cubeA)
                {
                    project.cubeA->source = editors[i].GetText();
                    text = &project.cubeA->source;
                }
                else if (i == 7 && project.sound)
                {
                    project.sound->source = editors[i].GetText();
                    text = &project.sound->source;
                }
                if (text != nullptr && this->onSourceEdit)
                {
                    this->onSourceEdit(i, *text);
                    markersRemapped = true;
                }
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
    editors[6].SetText(project.cubeA ? project.cubeA->source : "");
    editors[7].SetText(project.sound ? project.sound->source : "");
    selected = 0;
    requestedTab = 0;
    sourceChanged = false;
    markersRemapped = false;
}

void Workspace::syncEditor(const int index)
{
    assert(index >= 0 && index < 8);
    if (index == 0)
        editors[index].SetText(project.image.source);
    else if (index == 5)
        editors[index].SetText(*project.common);
    else if (index == 6)
        editors[index].SetText(project.cubeA->source);
    else if (index == 7)
        editors[index].SetText(project.sound->source);
    else
        editors[index].SetText(project.buffers[index - 1]->source);
}

static int passEditorIndex(const std::string_view pass)
{
    if (pass == "common") return 5;
    if (pass == "cubeA") return 6;
    if (pass == "sound") return 7;
    if (pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D')
        return pass[6] - 'A' + 1;
    return 0;
}

void Workspace::addPass(const std::string_view pass)
{
    app::addPass(project, pass, defaultBufferSource, defaultCubeSource, defaultSoundSource);
    syncEditor(passEditorIndex(pass));
}

void Workspace::passRemoved(const std::string_view pass)
{
    const int index = passEditorIndex(pass);
    if (selected == index || requestedTab == index)
    {
        selected = 0;
        requestedTab = 0;
    }
}

void Workspace::drawEditorColumn(WorkspaceFrame& frame, const ImGuiViewport* viewport, const float horizontalMargin,
    const float columnWidth, const bool tabsOnly)
{
    assert(viewport != nullptr);
    auto& compilePending = frame.compilePending;
    const auto& compileFlashUntil = frame.compileFlashUntil;
    const auto& compileFlashSuccess = frame.compileFlashSuccess;
    const auto& diagnostic = frame.diagnostic;
    const auto hasErrors = [&](const int tab)
    {
        const auto source = shaderSourceForTab(tab);
        return std::ranges::any_of(frame.shaderDiagnostics,
                                   [source](const auto& item) { return item.source == source; });
    };
    const auto tabLabel = [&](const std::string& name, const int tab)
    {
        return name + (hasErrors(tab) ? " [error]" : "") + "###" + name;
    };
    ImGui::BeginChild("Editor column", {columnWidth, 0});
    if (tabsOnly && ImGui::BeginTabBar("Passes"))
    {
        if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Leading))
            ImGui::OpenPopup("Add pass");
        if (ImGui::BeginPopup("Add pass"))
        {
            if (!project.common && ImGui::MenuItem("Common"))
            {
                sourceChanged = true;
                app::addPass(project, "common", defaultBufferSource, defaultCubeSource);
                editors[5].SetText("");
                requestedTab = 5;
            }
            for (int i = 0; i < 4; ++i)
            {
                const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                if (!project.buffers[i] && ImGui::MenuItem(label.c_str()))
                {
                    sourceChanged = true;
                    app::addPass(project, std::string("buffer") + char('A' + i), defaultBufferSource, defaultCubeSource);
                    editors[i + 1].SetText(project.buffers[i]->source);
                    requestedTab = i + 1;
                    compilePending = true;
                }
            }
            if (!project.cubeA && ImGui::MenuItem("Cube A"))
            {
                sourceChanged = true;
                app::addPass(project, "cubeA", defaultBufferSource, defaultCubeSource);
                editors[6].SetText(project.cubeA->source);
                requestedTab = 6;
                compilePending = true;
            }
            if (!project.sound && ImGui::MenuItem("Sound"))
            {
                sourceChanged = true;
                addPass("sound");
                requestedTab = 7;
                compilePending = true;
            }
            ImGui::EndPopup();
        }
        const auto imageLabel = tabLabel("Image", 0);
        if (ImGui::BeginTabItem(imageLabel.c_str(), nullptr, requestedTab == 0 ? ImGuiTabItemFlags_SetSelected : 0))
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
            const auto displayLabel = tabLabel(label, i + 1);
            if (ImGui::BeginTabItem(displayLabel.c_str(), &openTab,
                                    requestedTab == i + 1 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = i + 1;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass(std::string("buffer") + char('A' + i));
                if (selected == i + 1)
                {
                    selected = 0;
                    requestedTab = 0;
                }
                compilePending = true;
            }
        }
        if (project.cubeA)
        {
            bool openTab = true;
            const auto cubeLabel = tabLabel("Cube A", 6);
            if (ImGui::BeginTabItem(cubeLabel.c_str(), &openTab,
                                    requestedTab == 6 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = 6;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("cubeA");
                if (selected == 6)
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
            const auto commonLabel = tabLabel("Common", 5);
            if (ImGui::BeginTabItem(commonLabel.c_str(), &openTab,
                                    requestedTab == 5 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = 5;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("common");
                if (selected == 5)
                {
                    selected = 0;
                    requestedTab = 0;
                }
                compilePending = true;
            }
        }
        if (project.sound)
        {
            bool openTab = true;
            const auto label = tabLabel("Sound", 7);
            if (ImGui::BeginTabItem(label.c_str(), &openTab,
                requestedTab == 7 ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = 7;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("sound");
                if (selected == 7)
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
    if (tabsOnly)
    {
        ImGui::EndChild();
        return;
    }
    if (ImGui::CollapsingHeader("Shader Inputs"))
        ImGui::TextWrapped("iResolution  iTime  iTimeDelta  iFrame  iFrameRate  iMouse  iDate  "
                           "iSampleRate  iChannelTime  iChannelResolution  iChannel0-3");
    const auto& style = ImGui::GetStyle();
    const float cardHeight = selected != 5 && channelDock == ChannelDock::Right ?
        channelPanelHeight(ImGui::GetContentRegionAvail().x) : 0.0f;
    const float footerHeight = cardHeight + ImGui::GetFrameHeight() + style.ItemSpacing.y * 2.0f;
    const float editorHeight = std::max(60.0f, ImGui::GetContentRegionAvail().y - footerHeight);
    ImGui::PushFont(codeFont, codeFontSize);
    ImGui::PushID(selected);
    auto& editor = editors[selected];
    const auto source = shaderSourceForTab(selected);
    auto annotationRows = std::vector<std::size_t>{};
    if (hasErrors(selected))
        annotationRows.resize(editor.GetLineCount(), 0);
    for (const auto& item : frame.shaderDiagnostics)
        if (item.source == source && item.line > 0 && item.line <= annotationRows.size())
            ++annotationRows[item.line - 1];
    const auto& sourceText = selected == 0 ? project.image.source : selected == 5 ? *project.common
        : selected == 6 ? project.cubeA->source : selected == 7 ? project.sound->source
        : project.buffers[selected - 1]->source;
    auto lineCount = git::logicalLineCount(sourceText);
    auto refreshedLineCount = false;
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    editor.SetGutterRows([this, &frame, &sourceText, &lineCount, &refreshedLineCount](const TextEditor::GutterRow& row)
    {
        if (sourceChanged && !refreshedLineCount)
        {
            lineCount = git::logicalLineCount(sourceText);
            refreshedLineCount = true;
        }
        auto* draw = ImGui::GetWindowDrawList();
        assert(draw != nullptr);
        const auto scale = ImGui::GetStyle().FontScaleDpi;
        const auto clipMin = draw->GetClipRectMin();
        const auto clipMax = draw->GetClipRectMax();
        const GutterRow geometry { row.line, row.first, row.last, row.position.x, row.position.y,
            row.size.x, row.size.y };
        const GutterBounds clip { clipMin.x, clipMin.y, clipMax.x, clipMax.y };
        for (const auto& marker : gutterMarks(geometry, lineCount,
            frame.gitMarkers[static_cast<std::size_t>(selected)], clip, scale, sourceChanged && !markersRemapped))
        {
            const auto color = gutterColor(marker.kind);
            draw->AddRectFilled({marker.bounds.left, marker.bounds.top},
                {marker.bounds.right, marker.bounds.bottom}, IM_COL32(color.red, color.green, color.blue, 255),
                marker.kind == git::LineChangeKind::Deleted ? 2.0f * scale : 0.0f);
        }
    });
    editor.SetAnnotationRows(annotationRows, [this, &frame, source](const TextEditor::AnnotationRow& row)
    {
        if (sourceChanged)
            return;
        auto index = std::size_t{0};
        for (const auto& item : frame.shaderDiagnostics)
        {
            if (item.source != source || item.line != row.line + 1)
                continue;
            if (index++ != row.index)
                continue;

            auto* draw = ImGui::GetWindowDrawList();
            assert(draw != nullptr);
            const auto clipMin = draw->GetClipRectMin();
            const auto clipMax = draw->GetClipRectMax();
            const auto left = std::max(row.position.x, clipMin.x);
            const auto right = std::min(row.position.x + row.size.x, clipMax.x);
            const auto top = row.position.y;
            const auto bottom = top + row.size.y;
            if (left >= right)
                return;
            constexpr auto textColor = IM_COL32(255, 245, 245, 255);
            draw->AddRectFilled({left, top}, {right, bottom}, IM_COL32(165, 35, 42, 255));
            const auto textX = left + 4.0f;
            const auto ellipsisWidth = ImGui::CalcTextSize("...").x;
            const auto clipped = textX + ImGui::CalcTextSize(item.message.c_str()).x > right;
            const auto textRight = clipped ? std::max(textX, right - ellipsisWidth) : right;
            draw->PushClipRect({left, top}, {textRight, bottom}, true);
            draw->AddText({textX, top}, textColor, item.message.c_str());
            draw->PopClipRect();
            if (clipped && right - left > ellipsisWidth)
                draw->AddText({right - ellipsisWidth, top}, textColor, "...");
            if (bottom > clipMin.y && top < clipMax.y &&
                ImGui::IsMouseHoveringRect({left, std::max(top, clipMin.y)},
                                           {right, std::min(bottom, clipMax.y)}))
            {
                if (item.column > 0)
                    ImGui::SetTooltip("Column %zu: %s", item.column, item.message.c_str());
                else
                    ImGui::SetTooltip("%s", item.message.c_str());
            }
            return;
        }
    });
    editor.Render("Shader editor", {0, editorHeight}, ImGuiChildFlags_Borders);
    if (sourceChanged)
    {
        frame.shaderDiagnostics.clear();
        frame.diagnostic.clear();
        frame.compileCurrent = false;
        sourceChanged = false;
        markersRemapped = false;
    }
    const ImVec2 editorMin = ImGui::GetItemRectMin();
    const ImVec2 editorMax = ImGui::GetItemRectMax();
    if (const double remaining = frame.saveFlashUntil - frame.now(); remaining > 0)
    {
        const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
        auto* draw = ImGui::GetForegroundDrawList();
        assert(draw != nullptr);
        draw->AddRect(editorMin, editorMax, IM_COL32(50, 135, 255, alpha), 0.0f, 5.0f);
    }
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
    ImGui::SetItemTooltip("Alt+Enter");
    ImGui::SameLine();
    if (!frame.compileCurrent)
        ImGui::TextUnformatted("Edited");
    else if (diagnostic.empty())
        ImGui::Text("Compiled in %.2f sec", frame.compileDuration);
    else
    {
        ImGui::Text("Compiled in %.2f sec", frame.compileDuration);
        ImGui::SameLine();
        const auto label = frame.shaderDiagnostics.empty()
            ? std::string("Compilation failed")
            : std::to_string(frame.shaderDiagnostics.size()) +
              (frame.shaderDiagnostics.size() == 1 ? " error" : " errors");
        if (ImGui::Button(label.c_str()))
            ImGui::OpenPopup("Diagnostics");
    }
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
    channelSlots[1] = ImGui::GetCursorScreenPos();
    if (channelDock == ChannelDock::Right)
        drawChannelPanel(frame);
    ImGui::EndChild();
}

} // namespace ui
