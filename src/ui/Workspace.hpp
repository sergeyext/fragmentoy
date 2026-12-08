#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <TextEditor.h>
#include <imgui.h>

#include "app/Playback.hpp"
#include "app/ProjectOperations.hpp"
#include "assets/ChannelAssets.hpp"
#include "git/LineDiff.hpp"
#include "project/Project.hpp"
#include "render/ImageInputs.hpp"
#include "render/ShaderDiagnostic.hpp"
#include "ui/ChannelDrag.hpp"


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

enum class McpStatus
{
    Disabled,
    Enabled,
    Failed,
    Stopping
};

struct WorkspaceFrame
{
    const std::vector<assets::ChannelAsset>& assets;
    const std::array<std::vector<git::LineChange>, project::sourceCount>& gitMarkers;
    std::size_t catalogSize;
    std::string& diagnostic;
    std::vector<render::ShaderDiagnostic>& shaderDiagnostics;
    double compileDuration;
    bool& compileCurrent;
    const std::string& projectError;
    WorkspaceActions& actions;
    bool fullscreen;
    bool focused;
    McpStatus mcpStatus;
    int mcpPort;
    const bool& appImageEnabled;
    const bool& paused;
    const render::ImageFrame& playbackFrame;
    const double& compileFlashUntil;
    const double& saveFlashUntil;
    bool compileFlashSuccess;
    bool& compilePending;
    bool& toggleFullscreen;
    std::function<bool(bool)> save;
    std::function<void(bool)> setMcpEnabled;
    std::function<void(bool)> setAppImageEnabled;
    std::function<unsigned(app::PreviewInput)> renderPreview;
    std::function<unsigned(const project::ProjectChannel&)> channelPreview;
    std::function<unsigned(std::size_t)> catalogPreview;
    std::function<bool(std::string_view, int, const app::ChannelPatch&)> updateChannel;
    std::function<void(std::string_view)> removePass;
    std::function<void()> restart;
    std::function<void()> togglePause;
    std::function<double()> now;
};

struct WorkspaceShortcuts
{
    bool open = false;
    bool save = false;
    bool compile = false;
    bool togglePause = false;
    bool restart = false;
    bool escape = false;
};

WorkspaceShortcuts getWorkspaceShortcuts();

ImVec2 channelCardSize(float width);
float channelPanelHeight(float width);

class Workspace
{
public:
    Workspace(project::Project& authoredProject, ImFont* editorFont, std::string bufferSource, std::string cubeSource,
        std::string soundSource,
        std::function<void(project::SourceId, const std::string&)> onSourceEdit);
    void resetEditors();
    void syncEditor(project::SourceId id);
    void addPass(std::string_view pass);
    void passRemoved(std::string_view pass);
    void drawFrame(WorkspaceFrame& frame);

private:
    void drawPreviewColumn(const WorkspaceFrame& frame, float columnWidth);
    void drawChannelPanel(const WorkspaceFrame& frame);
    void drawEditorColumn(WorkspaceFrame& frame, const ImGuiViewport* viewport, float horizontalMargin,
        float columnWidth, bool tabsOnly);

    project::Project& project;
    std::string defaultBufferSource;
    std::string defaultCubeSource;
    std::string defaultSoundSource;
    std::function<void(project::SourceId, const std::string&)> onSourceEdit;
    ImFont* codeFont;
    std::array<TextEditor, project::sourceCount> editors;
    project::SourceId selected = project::SourceId::Image;
    std::optional<project::SourceId> requestedTab;
    float previewFraction = 0.5f;
    ChannelDock channelDock = ChannelDock::Right;
    ChannelDrag channelDrag;
    bool channelDragStarted = false;
    std::array<ImVec2, 2> channelSlots {};
    bool sourceChanged = false;
    bool markersRemapped = false;
};

} // namespace ui
