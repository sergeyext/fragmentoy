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

#include "App/CompilationState.hpp"
#include "App/BrowserImportChoice.h"
#include "App/Playback.hpp"
#include "App/ProjectOperations.hpp"
#include "Assets/ChannelAssets.hpp"
#include "Git/LineDiff.hpp"
#include "Project/Project.hpp"
#include "Render/ImageInputs.hpp"
#include "Render/ShaderDiagnostic.hpp"
#include "Render/SpirvOptimization.hpp"
#include "Ui/ChannelDrag.hpp"
#include "Ui/ExternalChangeDecision.h"
#include "Ui/PlaybackMetric.hpp"


namespace Ftoy::Ui
{
inline constexpr float codeFontSize = 14.0f * 96.0f / 72.0f;

bool playIconButton(const char* label, float size);

enum class ProjectAction
{
    None,
    New,
    Open,
    Close,
    BrowserImport
};

struct WorkspaceActions
{
    ProjectAction pendingAction = ProjectAction::None;
    ProjectAction confirmedAction = ProjectAction::None;
    ProjectAction confirmAction = ProjectAction::None;
    std::optional<App::BrowserImportChoice> browserImportChoice;
    bool showConfirm = false;
    bool showError = false;
    bool projectErrorOpen = false;
    bool showExternalChanges = false;
    bool externalChangeActive = false;
    std::vector<std::string> externalChangeFiles;
    bool externalChangeConflict = false;
    bool externalChangeAllowAlways = false;
    std::optional<ExternalChangeDecision> externalChangeDecision;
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
    ImFont* titleFont;
    const std::vector<Assets::ChannelAsset>& assets;
    const std::array<std::vector<Git::LineChange>, Project::sourceCount>& gitMarkers;
    std::size_t catalogSize;
    std::string& diagnostic;
    App::CompilationOutput& compilationOutput;
    std::vector<Render::ShaderDiagnostic>& shaderDiagnostics;
    double processedDuration;
    double driverDuration;
    bool& compileCurrent;
    const std::string& projectError;
    WorkspaceActions& actions;
    bool fullscreen;
    bool focused;
    McpStatus mcpStatus;
    int mcpPort;
    bool browserBridgeEnabled;
    const bool& appImageEnabled;
    const bool& loadExternalChanges;
    bool spirvSupported;
    bool spirvEnabled;
    Render::SpirvOptimization spirvOptimization = Render::SpirvOptimization::Conservative;
    const bool& spirvDontInline;
    const bool& spirvDontUnroll;
    const bool& alwaysSaveIntermediates;
    const bool& paused;
    bool muted;
    const Render::ImageFrame& playbackFrame;
    std::function<std::optional<double>()> getGpuFrameTimeMs;
    const double& compileFlashUntil;
    const double& saveFlashUntil;
    bool compileFlashSuccess;
    bool& compilePending;
    std::function<App::CompilationState()> getCompilationState;
    std::function<bool()> requestManualCompile;
    bool& toggleFullscreen;
    std::function<bool(bool)> save;
    std::function<void(bool)> setMcpEnabled;
    std::function<void(bool)> setBrowserBridgeEnabled;
    std::function<void(bool)> setAppImageEnabled;
    std::function<void(bool)> setLoadExternalChanges;
    std::function<void(bool)> setSpirvEnabled;
    std::function<void(Render::SpirvOptimization)> setSpirvOptimization;
    std::function<void(bool)> setSpirvDontInline;
    std::function<void(bool)> setSpirvDontUnroll;
    std::function<void(bool)> setAlwaysSaveIntermediates;
    std::function<unsigned(App::PreviewInput)> renderPreview;
    std::function<unsigned(const Project::ProjectChannel&)> channelPreview;
    std::function<unsigned(std::size_t)> catalogPreview;
    std::function<bool(std::string_view, int, const App::ChannelPatch&)> updateChannel;
    std::function<void(std::string_view)> removePass;
    std::function<void()> invalidateShaderPreparation;
    std::function<void()> cancelShaderPreparation;
    std::function<void()> restart;
    std::function<void()> togglePause;
    std::function<void()> toggleMute;
    std::function<double()> now;
};

struct WorkspaceShortcuts
{
    bool newProject = false;
    bool open = false;
    bool save = false;
    bool compile = false;
    bool togglePause = false;
    bool toggleMute = false;
    bool restart = false;
    bool escape = false;
};

WorkspaceShortcuts getWorkspaceShortcuts();

ImVec2 channelCardSize(float width);
float channelPanelHeight(float width);

class Workspace
{
public:
    Workspace(Project::Project& authoredProject, ImFont* editorFont, std::string bufferSource, std::string cubeSource,
        std::string soundSource, std::string volumeSource,
        std::function<void(Project::SourceId, const std::string&)> onSourceEdit);
    void resetEditors();
    void syncEditor(Project::SourceId id);
    void addPass(std::string_view pass);
    void passRemoved(std::string_view pass);
    void drawFrame(WorkspaceFrame& frame);

private:
    void drawPreviewColumn(const WorkspaceFrame& frame, float columnWidth);
    void drawChannelPanel(const WorkspaceFrame& frame);
    void drawEditorColumn(WorkspaceFrame& frame, float columnWidth, bool tabsOnly);

    Project::Project& project;
    std::string defaultBufferSource;
    std::string defaultCubeSource;
    std::string defaultSoundSource;
    std::string defaultVolumeSource;
    std::function<void(Project::SourceId, const std::string&)> onSourceEdit;
    ImFont* codeFont;
    std::array<TextEditor, Project::sourceCount> editors;
    TextEditor shaderInputs;
    bool shaderInputsFoldInitialized = false;
    bool lightTheme = false;
    Project::SourceId selected = Project::SourceId::Image;
    std::optional<Project::SourceId> requestedTab;
    float previewFraction = 0.5f;
    float outputFraction = 0.3f;
    bool showFrameTime = defaultShowFrameTime;
    ChannelDock channelDock = ChannelDock::Right;
    ChannelDrag channelDrag;
    bool channelDragStarted = false;
    std::array<ImVec2, 2> channelSlots {};
    bool sourceChanged = false;
    bool sourceTextChanged = false;
    bool markersRemapped = false;
};

} // namespace Ftoy::Ui
