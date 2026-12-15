#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "App/ProjectOperations.hpp"
#include "Git/LineDiff.hpp"

#include "ChannelPicker.hpp"
#include "CompilationProgress.hpp"
#include "GutterGeometry.hpp"
#include "Workspace.hpp"


namespace Ftoy::Ui
{
using Project::SourceId;
using Project::sourceIndex;

Workspace::Workspace(Project::Project& authoredProject, ImFont* editorFont, std::string bufferSource,
    std::string cubeSource, std::string soundSource, std::string volumeSource,
    std::function<void(SourceId, const std::string&)> onSourceEdit)
    : project(authoredProject), defaultBufferSource(std::move(bufferSource)), defaultCubeSource(std::move(cubeSource)),
      defaultSoundSource(std::move(soundSource)), defaultVolumeSource(std::move(volumeSource)),
      onSourceEdit(std::move(onSourceEdit)), codeFont(editorFont)
{
    assert(codeFont != nullptr);
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
    {
        const auto id = static_cast<SourceId>(i);
        auto& editor = editors[sourceIndex(id)];
        auto keyMappings = editor.GetKeyMappings();
        keyMappings.deleteMapping(ImGuiMod_Alt | ImGuiKey_UpArrow);
        keyMappings.deleteMapping(ImGuiMod_Alt | ImGuiKey_DownArrow);
        editor.SetKeyMappings(keyMappings);
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetPalette(TextEditor::GetDarkPalette());
        editor.SetShowWhitespacesEnabled(false);
        editor.SetTransactionCallback(
            [this, id](const auto&)
            {
                sourceChanged = true;
                sourceTextChanged = true;
                auto* text = project.getSource(id);
                if (text)
                    *text = editors[sourceIndex(id)].GetText();
                if (text != nullptr && this->onSourceEdit)
                {
                    this->onSourceEdit(id, *text);
                    markersRemapped = true;
                }
            });
    }
    shaderInputs.SetLanguage(TextEditor::LookupLanguage("GLSL"));
    shaderInputs.SetReadOnlyEnabled(true);
    shaderInputs.SetShowLineNumbersEnabled(false);
    shaderInputs.SetShowWhitespacesEnabled(false);
    shaderInputs.SetShowCurrentLineHighlightEnabled(false);
    shaderInputs.SetLineFoldingEnabled(true);
    shaderInputs.SetText(
        "uniform vec3      iResolution;           // xy: viewport resolution in pixels, z: pixel aspect ratio\n"
        "uniform float     iTime;                 // shader playback time in seconds\n"
        "uniform float     iTimeDelta;            // render time in seconds\n"
        "uniform float     iFrameRate;            // shader frame rate (in frames per second)\n"
        "uniform int       iFrame;                // shader playback frame\n"
        "uniform float     iChannelTime[4];       // channel playback time in seconds\n"
        "uniform vec3      iChannelResolution[4]; // channel resolution in texels\n"
        "uniform vec4      iMouse;                // mouse pixel coords. xy: current (if MLB down), zw: click\n"
        "uniform samplerXX iChannel0..3;          // input channel. XX = 2D/Cube/3D\n"
        "uniform vec4      iDate;                 // (year, month, day, time in seconds)\n"
        "uniform float     iSampleRate;           // sound sample rate (i.e., 48000)\n"
        "uniform struct    iGamepad {             // Gamepad state, if one is connected\n"
        "                  vec4  stick[2];        // [0]=left, [1]=right, .xy=axes, .z=press\n"
        "                  vec4  buttons;         // .x=bottom, .y=right, .z=left, .w=top\n"
        "                  vec2  bumper;          // .x=left, .y=right\n"
        "                  vec2  trigger;         // .x=left, .y=right\n"
        "                  vec4  dpad;            // .x=up, .y=down, .z=left, .w=right\n"
        "                  vec2  controls;        // .x=View/Share/+, .y=Menu/Options/-\n"
        "                  float home;\n"
        "                  float connected; };    // 0.0=off, 1.0=on");
    resetEditors();
    requestedTab.reset();
}

void Workspace::resetEditors()
{
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
        syncEditor(static_cast<SourceId>(i));
    selected = SourceId::Image;
    requestedTab = SourceId::Image;
    sourceChanged = false;
    sourceTextChanged = false;
    markersRemapped = false;
}

void Workspace::syncEditor(const SourceId id)
{
    const auto* text = project.getSource(id);
    editors[sourceIndex(id)].SetText(text ? *text : "");
}

void Workspace::addPass(const std::string_view pass)
{
    App::addPass(project, pass, defaultBufferSource, defaultCubeSource, defaultSoundSource, defaultVolumeSource);
    syncEditor(*Project::sourceIdForName(pass));
}

void Workspace::passRemoved(const std::string_view pass)
{
    const auto id = Project::sourceIdForName(pass);
    if (id && (selected == *id || requestedTab == *id))
    {
        selected = SourceId::Image;
        requestedTab = SourceId::Image;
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
    const auto hasErrors = [&](const SourceId tab)
    {
        const auto source = tab;
        return std::ranges::any_of(frame.shaderDiagnostics,
                                   [source](const auto& item) { return item.source == source; });
    };
    const auto tabLabel = [&](const std::string& name, const SourceId tab)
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
                App::addPass(project, "common", defaultBufferSource, defaultCubeSource);
                editors[sourceIndex(SourceId::Common)].SetText("");
                requestedTab = SourceId::Common;
            }
            for (int i = 0; i < 4; ++i)
            {
                const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                if (!project.buffers[i] && ImGui::MenuItem(label.c_str()))
                {
                    sourceChanged = true;
                    App::addPass(project, std::string("buffer") + char('A' + i), defaultBufferSource, defaultCubeSource);
                    editors[sourceIndex(Project::bufferSourceId(i))].SetText(project.buffers[i]->source);
                    requestedTab = Project::bufferSourceId(i);
                    compilePending = true;
                }
            }
            if (!project.cubeA && ImGui::MenuItem("Cube A"))
            {
                sourceChanged = true;
                App::addPass(project, "cubeA", defaultBufferSource, defaultCubeSource);
                editors[sourceIndex(SourceId::CubeA)].SetText(project.cubeA->source);
                requestedTab = SourceId::CubeA;
                compilePending = true;
            }
            if (!project.volumeA && ImGui::MenuItem("Volume A"))
            {
                sourceChanged = true;
                addPass("volumeA");
                requestedTab = SourceId::VolumeA;
                compilePending = true;
            }
            if (!project.sound && ImGui::MenuItem("Sound"))
            {
                sourceChanged = true;
                addPass("sound");
                requestedTab = SourceId::Sound;
                compilePending = true;
            }
            ImGui::EndPopup();
        }
        if (project.common)
        {
            bool openTab = true;
            const auto commonLabel = tabLabel("Common", SourceId::Common);
            if (ImGui::BeginTabItem(commonLabel.c_str(), &openTab,
                                    requestedTab == SourceId::Common ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = SourceId::Common;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("common");
                if (selected == SourceId::Common)
                {
                    selected = SourceId::Image;
                    requestedTab = SourceId::Image;
                }
                compilePending = true;
            }
        }
        for (int i = 0; i < 4; ++i)
        {
            if (!project.buffers[i])
                continue;
            bool openTab = true;
            const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
            const auto displayLabel = tabLabel(label, Project::bufferSourceId(i));
            if (ImGui::BeginTabItem(displayLabel.c_str(), &openTab,
                                    requestedTab == Project::bufferSourceId(i) ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = Project::bufferSourceId(i);
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass(std::string("buffer") + char('A' + i));
                if (selected == Project::bufferSourceId(i))
                {
                    selected = SourceId::Image;
                    requestedTab = SourceId::Image;
                }
                compilePending = true;
            }
        }
        if (project.cubeA)
        {
            bool openTab = true;
            const auto cubeLabel = tabLabel("Cube A", SourceId::CubeA);
            if (ImGui::BeginTabItem(cubeLabel.c_str(), &openTab,
                                    requestedTab == SourceId::CubeA ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = SourceId::CubeA;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("cubeA");
                if (selected == SourceId::CubeA)
                {
                    selected = SourceId::Image;
                    requestedTab = SourceId::Image;
                }
                compilePending = true;
            }
        }
        if (project.volumeA)
        {
            bool openTab = true;
            const auto label = tabLabel("Volume A", SourceId::VolumeA);
            if (ImGui::BeginTabItem(label.c_str(), &openTab,
                requestedTab == SourceId::VolumeA ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = SourceId::VolumeA;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("volumeA");
                if (selected == SourceId::VolumeA)
                {
                    selected = SourceId::Image;
                    requestedTab = SourceId::Image;
                }
                compilePending = true;
            }
        }
        if (project.sound)
        {
            bool openTab = true;
            const auto label = tabLabel("Sound", SourceId::Sound);
            if (ImGui::BeginTabItem(label.c_str(), &openTab,
                requestedTab == SourceId::Sound ? ImGuiTabItemFlags_SetSelected : 0))
            {
                selected = SourceId::Sound;
                ImGui::EndTabItem();
            }
            if (!openTab)
            {
                sourceChanged = true;
                frame.removePass("sound");
                if (selected == SourceId::Sound)
                {
                    selected = SourceId::Image;
                    requestedTab = SourceId::Image;
                }
                compilePending = true;
            }
        }
        const auto imageLabel = tabLabel("Image", SourceId::Image);
        if (ImGui::BeginTabItem(imageLabel.c_str(), nullptr, requestedTab == SourceId::Image ? ImGuiTabItemFlags_SetSelected : 0))
        {
            selected = SourceId::Image;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
        if (requestedTab == selected)
            requestedTab.reset();
    }
    if (tabsOnly)
    {
        ImGui::EndChild();
        return;
    }
    if (ImGui::CollapsingHeader("Shader Inputs"))
    {
        auto palette = lightTheme ? TextEditor::GetLightPalette() : TextEditor::GetDarkPalette();
        palette[static_cast<std::size_t>(TextEditor::Color::background)] =
            ImGui::ColorConvertFloat4ToU32(ImGui::GetStyleColorVec4(ImGuiCol_ChildBg));
        palette[static_cast<std::size_t>(TextEditor::Color::whitespace)] = IM_COL32(0, 0, 0, 0);
        palette[static_cast<std::size_t>(TextEditor::Color::matchingBracketActive)] = IM_COL32(0, 0, 0, 0);
        shaderInputs.SetPalette(palette);
        ImGui::PushFont(codeFont, codeFontSize);
        const auto lineCount = !shaderInputsFoldInitialized || shaderInputs.IsLineFolded(11) ? 12.0f : 20.0f;
        const auto height = ImGui::GetTextLineHeight() * lineCount + ImGui::GetStyle().ScrollbarSize;
        shaderInputs.Render("Shader input declarations", {0.0f, height});
        if (!shaderInputsFoldInitialized && shaderInputs.IsLineFoldable(11))
        {
            shaderInputs.ToggleAtLine(11);
            shaderInputsFoldInitialized = true;
        }
        ImGui::PopFont();
    }
    const auto& style = ImGui::GetStyle();
    const float cardHeight = selected != SourceId::Common && channelDock == ChannelDock::Right ?
        channelPanelHeight(ImGui::GetContentRegionAvail().x) : 0.0f;
    const float footerHeight = cardHeight + ImGui::GetFrameHeight() + style.ItemSpacing.y * 2.0f;
    const float editorHeight = std::max(60.0f, ImGui::GetContentRegionAvail().y - footerHeight);
    ImGui::PushFont(codeFont, codeFontSize);
    ImGui::PushID(static_cast<int>(sourceIndex(selected)));
    auto& editor = editors[sourceIndex(selected)];
    const auto source = selected;
    auto annotationRows = std::vector<std::size_t>{};
    if (hasErrors(selected))
        annotationRows.resize(editor.GetLineCount(), 0);
    for (const auto& item : frame.shaderDiagnostics)
        if (item.source == source && item.line > 0 && item.line <= annotationRows.size())
            ++annotationRows[item.line - 1];
    const auto& sourceText = *project.getSource(selected);
    auto lineCount = Git::logicalLineCount(sourceText);
    auto refreshedLineCount = false;
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    editor.SetGutterRows([this, &frame, &sourceText, &lineCount, &refreshedLineCount](const TextEditor::GutterRow& row)
    {
        if (sourceChanged && !refreshedLineCount)
        {
            lineCount = Git::logicalLineCount(sourceText);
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
            frame.gitMarkers[sourceIndex(selected)], clip, scale, sourceChanged && !markersRemapped))
        {
            const auto color = gutterColor(marker.kind);
            draw->AddRectFilled({marker.bounds.left, marker.bounds.top},
                {marker.bounds.right, marker.bounds.bottom}, IM_COL32(color.red, color.green, color.blue, 255),
                marker.kind == Git::LineChangeKind::Deleted ? 2.0f * scale : 0.0f);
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
    const auto editorMin = ImGui::GetItemRectMin();
    const auto editorMax = ImGui::GetItemRectMax();
    if (ImGui::BeginPopupContextItem("Editor context menu"))
    {
        const auto hasSelection = editor.AnyCursorHasSelection();
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSelection))
            editor.Copy();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasSelection))
            editor.Cut();
        if (ImGui::MenuItem("Paste", "Ctrl+V"))
            editor.Paste();
        if (ImGui::MenuItem("Select All", "Ctrl+A"))
            editor.SelectAll();
        ImGui::EndPopup();
    }
    if (sourceChanged)
    {
        if (sourceTextChanged)
            frame.cancelShaderPreparation();
        else
            frame.invalidateShaderPreparation();
        frame.shaderDiagnostics.clear();
        frame.diagnostic.clear();
        frame.compileCurrent = false;
        sourceChanged = false;
        sourceTextChanged = false;
        markersRemapped = false;
    }
    if (const double remaining = frame.saveFlashUntil - frame.now(); remaining > 0)
    {
        const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
        auto* draw = ImGui::GetForegroundDrawList();
        assert(draw != nullptr);
        draw->AddRect(editorMin, editorMax, IM_COL32(50, 135, 255, alpha), 0.0f, 5.0f);
    }
    const auto now = frame.now();
    const auto busy = App::isCompilationBusy(frame.getCompilationState());
    if (busy)
    {
        auto* draw = ImGui::GetForegroundDrawList();
        assert(draw != nullptr);
        const auto alpha = static_cast<int>(compilationPulseAlpha(now) * 255.0f);
        draw->AddRect(editorMin, editorMax, IM_COL32(255, 220, 40, alpha), 0.0f, 4.0f);
    }
    else if (const double remaining = compileFlashUntil - now; remaining > 0)
    {
        const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
        const ImU32 color = compileFlashSuccess ? IM_COL32(40, 235, 110, alpha) : IM_COL32(255, 65, 70, alpha);
        auto* draw = ImGui::GetForegroundDrawList();
        assert(draw != nullptr);
        draw->AddRect(editorMin, editorMax, color, 0.0f, 4.0f);
    }
    ImGui::PopID();
    ImGui::PopFont();
    const auto buttonSize = std::max(24.0f, ImGui::GetFrameHeight());
    if (busy)
    {
        ImGui::BeginDisabled();
        ImGui::Button("##compiling", {buttonSize, buttonSize});
        ImGui::EndDisabled();
        const auto min = ImGui::GetItemRectMin();
        const auto max = ImGui::GetItemRectMax();
        const ImVec2 center { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f };
        auto* draw = ImGui::GetWindowDrawList();
        assert(draw != nullptr);
        constexpr auto period = 1.0;
        const auto phase = std::fmod(now, period) * 2.0 * std::numbers::pi;
        const auto angle = static_cast<float>(phase);
        draw->PathArcTo(center, buttonSize * 0.25f, angle, angle + 4.5f, 24);
        draw->PathStroke(ImGui::GetColorU32(ImGuiCol_TextDisabled), ImDrawFlags_None, 2.0f);
    }
    else if (playIconButton("Comple (Alt+Enter)", buttonSize))
        (void)frame.requestManualCompile();
    ImGui::SameLine();
    if (busy)
        ImGui::TextUnformatted("Compiling...");
    else if (!frame.compileCurrent)
        ImGui::TextUnformatted("Edited");
    else if (diagnostic.empty())
        ImGui::TextUnformatted(formatCompilationDurations(frame.processedDuration, frame.driverDuration).c_str());
    else
    {
        ImGui::TextUnformatted(formatCompilationDurations(frame.processedDuration, frame.driverDuration).c_str());
        ImGui::SameLine();
        const auto label = frame.shaderDiagnostics.empty()
            ? std::string("Compilation failed")
            : std::to_string(frame.shaderDiagnostics.size()) +
              (frame.shaderDiagnostics.size() == 1 ? " error" : " errors");
        if (ImGui::Button(label.c_str()))
            ImGui::OpenPopup("Diagnostics");
    }
    char count[64];
    std::snprintf(count, sizeof(count), "%zu chars", editors[sourceIndex(selected)].GetText().size());
    const auto width = ImGui::CalcTextSize(count).x;
    const auto right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const auto target = right - width;
    if (target >= ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x)
        ImGui::SameLine(0.0f, target - ImGui::GetItemRectMax().x);
    else
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() +
            ImGui::GetContentRegionAvail().x - width));
    ImGui::TextUnformatted(count);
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

} // namespace Ftoy::Ui
