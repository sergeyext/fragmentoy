#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <TextEditor.h>
#include <imgui.h>

#include "app/Playback.hpp"
#include "assets/ChannelAssets.hpp"
#include "project/Project.hpp"
#include "render/ImageInputs.hpp"
#include "render/ShaderDiagnostic.hpp"


namespace ui
{
inline constexpr float codeFontSize = 14.0f * 96.0f / 72.0f;

enum class ProjectAction
{
    None,
    New,
    Open,
    Close
};

struct WorkspaceActions
{
    ProjectAction pendingAction = ProjectAction::None;
    ProjectAction confirmedAction = ProjectAction::None;
    ProjectAction confirmAction = ProjectAction::None;
    bool showConfirm = false;
    bool showError = false;
    bool projectErrorOpen = false;
};

struct WorkspaceFrame
{
    const std::vector<assets::ChannelAsset>& assets;
    std::size_t catalogSize;
    const std::filesystem::path& projectPath;
    std::string& diagnostic;
    std::vector<render::ShaderDiagnostic>& shaderDiagnostics;
    double compileDuration;
    bool& compileCurrent;
    const std::string& projectError;
    WorkspaceActions& actions;
    bool fullscreen;
    const bool& paused;
    const render::ImageFrame& playbackFrame;
    const double& compileFlashUntil;
    bool compileFlashSuccess;
    bool& compilePending;
    bool& toggleFullscreen;
    std::function<bool(bool)> save;
    std::function<bool()> isDirty;
    std::function<unsigned(app::PreviewInput)> renderPreview;
    std::function<unsigned(const project::ProjectChannel&)> channelPreview;
    std::function<unsigned(std::size_t)> catalogPreview;
    std::function<void()> restart;
    std::function<void()> togglePause;
    std::function<double()> now;
};

struct WorkspaceShortcuts
{
    bool open = false;
    bool save = false;
    bool compile = false;
    bool escape = false;
};

WorkspaceShortcuts getWorkspaceShortcuts();
void drawSaveFlash(double remaining);

class Workspace
{
public:
    Workspace(project::Project& authoredProject, ImFont* editorFont);
    void resetEditors();
    void drawFrame(WorkspaceFrame& frame);

private:
    std::array<int, 2> drawPreview(ImVec2 size, WorkspaceFrame& frame);
    void drawPreviewColumn(WorkspaceFrame& frame, float columnWidth);
    void drawEditorColumn(WorkspaceFrame& frame, const ImGuiViewport* viewport, float horizontalMargin);

    project::Project& project;
    ImFont* codeFont;
    std::array<TextEditor, 6> editors;
    int selected = 0;
    int requestedTab = -1;
    bool sourceChanged = false;
};

} // namespace ui
