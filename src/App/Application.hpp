#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "App/CompilationState.hpp"
#include "App/Playback.hpp"
#include "App/ProjectSession.hpp"
#include "Mcp/Dispatcher.hpp"
#include "Render/ImageRenderer.hpp"


namespace Ftoy::App
{
void runApplication(
    const char* projectPath, bool mcpEnabled, int mcpPort, const std::string& mcpToken,
    std::optional<bool> spirvOverride = std::nullopt);

struct AutomatedFrame
{
    std::function<void()> beforeFrame;
    std::function<void(ProjectSession&)> edit;
    Mcp::Dispatcher::Completion mcpCompile;
    bool waitForVideo = false;
    bool waitForShader = false;
    std::optional<bool> setSpirv;
    std::optional<bool> setAlwaysSaveIntermediates;
    std::function<void(bool)> observeProjectDirty;
    bool manualCompile = false;
    bool cancelPendingCompile = false;
    std::function<void(bool)> manualCompileResult;
    std::function<void(CompilationState)> observeCompilationState;
    std::function<void(const CompilationOutput&)> observeCompilationOutput;
    bool compile = false;
    bool expectCompileFailure = false;
    bool requestCompile = false;
    bool expectCompilePending = false;
    bool togglePause = false;
    // Temporarily resume a paused run for one frame; the desktop has no separate step command.
    bool resumeOneFrame = false;
    bool restart = false;
    bool reload = false;
    int width = 0;
    int height = 0;
};

struct AutomatedRun
{
    std::filesystem::path projectPath;
    std::filesystem::path resourcesPath;
    int width = 0;
    int height = 0;
    int frames = 0;
    double delta = 1.0 / 60.0;
    std::array<float, 4> date {};
    PreviewInput input {};
    decltype(Render::ImageFrame::keyboard) keyboard {};
    int audioFramesPerFrame = 0;
    int audioUnderrunAtFrame = -1;
    int audioUnderrunFrames = 0;
    std::vector<float>* audioSamples = nullptr;
    int replaceProjectAtFrame = -1;
    std::filesystem::path replacementProjectPath;
    bool expectReplacementCompileFailure = false;
    // Exercise interactive video preparation with a synchronized worker hook.
    bool asynchronousVideo = false;
    bool asynchronousShaders = false;
    bool spirvPreference = false;
    std::optional<std::filesystem::path> settingsPath;
    std::optional<bool> spirvOverride;
    bool forceSpirvUnsupported = false;
    std::function<void(bool)> reportSpirvCapability;
    std::function<void()> beforeRenderer;
    Render::ShaderPreparationWorker::Prepare prepareShader = Render::prepareShader;
    std::function<void()> videoInitializing;
    std::vector<AutomatedFrame> frameActions;
    std::vector<Render::CapturedImage>* frameImages = nullptr;
};

Render::CapturedImage runAutomated(const AutomatedRun& configuration);
} // namespace Ftoy::App
