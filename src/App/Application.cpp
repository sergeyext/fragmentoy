#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ApplicationSettings.hpp"
#include "BrowserImport.hpp"
#include "CompilationState.hpp"
#include "ExternalChanges.hpp"
#include "GitGutter.hpp"
#include "McpRuntime.hpp"
#include "BrowserBridge/Server.hpp"
#include "Playback.hpp"
#include "ProjectOperations.hpp"
#include "ProjectFileWatcher.hpp"
#include "ProjectSession.hpp"
#include "SoundPlayback.hpp"
#include "ShaderFailureDump.hpp"
#include "Mcp/Dispatcher.hpp"
#include "Platform/ChannelThumbnails.hpp"
#include "Platform/Desktop.hpp"
#include "Platform/ResourcePaths.hpp"
#include "Project/ProjectFile.hpp"
#include "Project/ProjectPaths.hpp"
#include "Render/ImageRenderer.hpp"
#include "Ui/Workspace.hpp"
#include "Video/VideoStreams.hpp"

#include "Application.hpp"


namespace Ftoy::App
{
namespace
{
class FrameLifecycle
{
public:
    FrameLifecycle(ProjectSession& session, std::unique_ptr<Render::ImageRenderer>& renderer,
                   Playback& playback, std::string& diagnostic, std::vector<Render::ShaderDiagnostic>& shaderDiagnostics,
                   const bool deterministic = false, const std::function<void()>* initializing = nullptr,
                   const bool asynchronousVideo = false, const bool asynchronousShaders = false)
        : session(session), renderer(renderer), playback(playback), diagnostic(diagnostic),
          shaderDiagnostics(shaderDiagnostics), sound(deterministic), videos(deterministic && !asynchronousVideo, initializing),
          deterministic(deterministic && !asynchronousShaders)
    {
    }

    void setAlwaysSaveIntermediates(ApplicationSettingsStorage& storage, const bool enabled)
    {
        auto settings = storage.getSettings();
        settings.alwaysSaveIntermediates = enabled;
        storage.save(settings);
        alwaysSaveIntermediates = enabled;
    }

    std::optional<bool> beginFrame()
    {
        if (deterministic)
        {
            if (!std::exchange(compilePending, false))
                return std::nullopt;
            return compile();
        }
        if (requestedProject && !sameShaderProject(*requestedProject, session.getProject()))
        {
            invalidatePreparation();
        }
        if (std::exchange(compilePending, false))
        {
            try
            {
                videos.beginCompile(session);
                auto project = session.prepareRenderProject([&](const auto& source, auto& channel)
                {
                    videos.prepare(session, source, channel, projectResetPending ? 0 : playback.getFrame().time);
                });
                requestedProject = session.getProject();
                renderProject = std::move(project);
                requestPath = session.getPath();
                requestGeneration = renderer->submitPreparation(*renderProject);
                compilationState = CompilationState::Running;
                diagnostic.clear();
            }
            catch (const Video::VideoPending&)
            {
                requestedProject.reset();
                renderProject.reset();
                compilePending = true;
                diagnostic = "Video preparation is pending";
                return std::nullopt;
            }
            catch (const std::exception& error)
            {
                requestedProject.reset();
                renderProject.reset();
                videos.prune(*renderer);
                shaderDiagnostics.clear();
                diagnostic = error.what();
                processedDuration = 0.0;
                driverDuration = 0.0;
                compilationState = CompilationState::Failed;
                compilationOutput.complete(false, diagnostic);
                completeMcp(false);
                return false;
            }
        }
        return completePrepared(renderer->pollPreparation());
    }

    std::optional<bool> waitUntilShaderReady()
    {
        if (!renderProject)
            return std::nullopt;
        auto prepared = renderer->waitPreparation(requestGeneration, std::chrono::seconds(10));
        if (!prepared)
            throw std::runtime_error("Timed out waiting for shader preparation");
        return completePrepared(std::move(prepared));
    }

    bool compile()
    {
        requestedProject.reset();
        renderProject.reset();
        processedDuration = 0.0;
        driverDuration = 0.0;
        try
        {
            videos.beginCompile(session);
            const auto project = session.prepareRenderProject([&](const auto& source, auto& channel)
            {
                videos.prepare(session, source, channel, projectResetPending ? 0 : playback.getFrame().time);
            });
            const auto path = session.getPath();
            const auto generation = renderer->submitPreparation(project);
            auto prepared = renderer->waitPreparation(generation);
            if (!prepared)
            {
                diagnostic = "Shader preparation did not complete";
                finishCompile(false);
                return false;
            }
            processedDuration = prepared->duration;
            bool shaderFailure = false;
            std::vector<Render::ProgramBinary> binaries;
            const auto result = renderer->publishPrepared(project, *prepared, diagnostic, &shaderDiagnostics,
                &driverDuration, &shaderFailure, path.empty() ? nullptr : &binaries, alwaysSaveIntermediates);
            const auto dumpNotice = saveCompilationIntermediates(path, project, *prepared, result, shaderFailure, binaries);
            const auto internalSizes = result ? renderer->getInternalBinarySizes() : std::vector<std::size_t>{};
            finishCompile(result, formatCompilationStatistics(processedDuration, driverDuration, project, *prepared,
                internalSizes) + dumpNotice);
            return result;
        }
        catch (const Video::VideoPending&)
        {
            compilePending = true;
            diagnostic = "Video preparation is pending";
            return false;
        }
        catch (const std::exception& error)
        {
            videos.prune(*renderer);
            shaderDiagnostics.clear();
            diagnostic = error.what();
            compilationState = CompilationState::Failed;
            compilationOutput.complete(false, diagnostic);
            std::cerr << diagnostic << '\n';
            return false;
        }
    }

    bool compileRequested()
    {
        compilePending = false;
        requestedProject.reset();
        renderProject.reset();
        return compile();
    }

    void requestMcpCompile(Mcp::Dispatcher::Completion completion)
    {
        invalidatePreparation();
        mcpCompletion = std::move(completion);
        compilePending = true;
    }

    [[nodiscard]] CompilationState getCompilationState() const
    {
        return compilePending ? CompilationState::Pending : compilationState;
    }

    void invalidatePreparation()
    {
        if (mcpCompletion)
        {
            auto completion = std::exchange(mcpCompletion, {});
            completion(Mcp::DispatchResult {{}, "Compilation superseded"});
        }
        if (isCompilationBusy(getCompilationState()))
            compilationState = CompilationState::Superseded;
        requestedProject.reset();
        renderProject.reset();
        renderer->invalidatePreparation();
    }

    bool requestManualCompilation()
    {
        if (isCompilationBusy(getCompilationState()))
            return false;
        invalidatePreparation();
        compilePending = true;
        return true;
    }

    void resetSound()
    {
        sound.reset(*renderer);
    }

    void restartVideo()
    {
        restartVideoFrame = videos.restart(*renderer, diagnostic);
    }

    void resetForProject(const double now)
    {
        // Keep the published renderer alive until the new project's media and
        // shaders have both been staged successfully.
        projectResetPending = true;
        invalidatePreparation();
        playback.resetForProject(now);
        static_cast<void>(sound.setPaused(false));
        compilePending = true;
        diagnostic.clear();
        shaderDiagnostics.clear();
    }

    void toggleMute()
    {
        sound.setMuted(!sound.getMuted());
    }

    [[nodiscard]] bool getMuted() const
    {
        return sound.getMuted();
    }

    void setPaused(const bool paused)
    {
        if (!sound.setPaused(paused))
            diagnostic = paused ? "Cannot stop audio output" : "Cannot start audio output";
    }

    bool consumeSound(const std::span<float> samples)
    {
        return sound.consumeDeterministic(samples);
    }

    bool render(const PreviewInput& input, const double now, const decltype(Render::ImageFrame::keyboard)& keyboard,
                const std::optional<std::array<float, 4>>& date = std::nullopt)
    {
        if (restartClockOnRender)
        {
            playback.restart(now);
            restartClockOnRender = false;
        }
        playback.setKeyboard(keyboard);
        const auto& frame = playback.prepareFrame(input, now, date);
        if (input.width <= 0 || input.height <= 0) return false;
        if (!videos.update(*renderer, frame.time, diagnostic)) return false;
        if (!renderer->render(input.width, input.height, frame, !playback.getPaused() || restartVideoFrame,
            [&] { sound.service(*renderer, frame, diagnostic); })) return false;
        restartVideoFrame = false;
        playback.advanceFrame();
        return true;
    }

    double processedDuration = 0.0;
    double driverDuration = 0.0;
    bool compilePending = true;
    CompilationOutput compilationOutput;
    bool alwaysSaveIntermediates = false;

    bool waitUntilVideoReady()
    {
        return videos.waitUntilReady();
    }

private:
    std::optional<bool> completePrepared(std::optional<Render::ShaderPreparationResult> prepared)
    {
        if (!prepared || !renderProject || prepared->generation != requestGeneration)
            return std::nullopt;
        if (!requestedProject || !sameShaderProject(*requestedProject, session.getProject()))
        {
            requestedProject.reset();
            renderProject.reset();
            return std::nullopt;
        }
        processedDuration = prepared->duration;
        driverDuration = 0.0;
        bool shaderFailure = false;
        std::vector<Render::ProgramBinary> binaries;
        const auto result = renderer->publishPrepared(*renderProject, *prepared, diagnostic,
            &shaderDiagnostics, &driverDuration, &shaderFailure, requestPath.empty() ? nullptr : &binaries,
            alwaysSaveIntermediates);
        const auto dumpNotice = saveCompilationIntermediates(requestPath, *renderProject, *prepared, result, shaderFailure,
            binaries);
        const auto internalSizes = result ? renderer->getInternalBinarySizes() : std::vector<std::size_t>{};
        const auto statistics = formatCompilationStatistics(processedDuration, driverDuration, *renderProject, *prepared,
            internalSizes) + dumpNotice;
        requestedProject.reset();
        renderProject.reset();
        finishCompile(result, statistics);
        return result;
    }

    std::string saveCompilationIntermediates(const std::filesystem::path& path, const Render::ImageProject& project,
        const Render::ShaderPreparationResult& prepared, const bool success, const bool shaderFailure,
        const std::vector<Render::ProgramBinary>& binaries)
    {
        std::string notice;
        if (success && alwaysSaveIntermediates)
            dumpShaderIntermediates(path, project, prepared, notice, true, binaries);
        else if (shaderFailure)
            dumpShaderIntermediates(path, project, prepared, diagnostic, false, binaries);
        return notice;
    }

    static bool sameShaderProject(const Project::Project& first, const Project::Project& second)
    {
        return first.common == second.common && first.buffers == second.buffers && first.cubeA == second.cubeA &&
            first.volumeA == second.volumeA && first.sound == second.sound && first.image == second.image;
    }

    void completeMcp(const bool result)
    {
        if (!mcpCompletion)
            return;
        auto completion = std::exchange(mcpCompletion, {});
        Mcp::DispatchResult response;
        response.success = result;
        response.value = diagnostic;
        for (const auto& item : shaderDiagnostics)
            response.diagnostics.push_back({ Project::sourceName(item.source), item.line, item.column, item.message });
        const auto path = session.getPath().generic_u8string();
        response.path.assign(path.begin(), path.end());
        response.dirty = session.isDirty();
        completion(std::move(response));
    }

    void finishCompile(const bool result, const std::string& statistics = {})
    {
        compilationState = result ? CompilationState::Succeeded : CompilationState::Failed;
        compilationOutput.complete(result, diagnostic, statistics);
        videos.prune(*renderer);
        if (!result)
        {
            completeMcp(false);
            return;
        }
        if (projectResetPending)
        {
            restartVideoFrame = videos.restart(*renderer, diagnostic);
            renderer->restart();
            sound.reset(*renderer);
            projectResetPending = false;
            restartClockOnRender = true;
        }
        sound.publish(session.getProject().sound.has_value(), *renderer);
        completeMcp(true);
    }

    ProjectSession& session;
    std::unique_ptr<Render::ImageRenderer>& renderer;
    Playback& playback;
    std::string& diagnostic;
    std::vector<Render::ShaderDiagnostic>& shaderDiagnostics;
    SoundPlayback sound;
    Video::VideoStreams videos;
    bool deterministic = false;
    CompilationState compilationState = CompilationState::Pending;
    Mcp::Dispatcher::Completion mcpCompletion;
    std::optional<Project::Project> requestedProject;
    std::optional<Render::ImageProject> renderProject;
    std::uint64_t requestGeneration = 0;
    std::filesystem::path requestPath;
    bool restartVideoFrame = false;
    bool projectResetPending = true;
    bool restartClockOnRender = false;
};
}

static void requireResources(const std::filesystem::path& resources)
{
    const auto manifest = resources / "assets.json";
    if (!std::filesystem::is_regular_file(manifest))
    {
        throw std::runtime_error("Cannot open asset manifest: " + Project::pathUtf8(manifest));
    }
}

Render::CapturedImage runAutomated(const AutomatedRun& configuration)
{
    if (configuration.projectPath.empty() || configuration.width <= 0 || configuration.height <= 0 ||
        configuration.frames <= 0 || configuration.audioFramesPerFrame < 0 || configuration.audioUnderrunFrames < 0 ||
        (configuration.replaceProjectAtFrame >= 0 && configuration.replacementProjectPath.empty()) ||
        !std::isfinite(configuration.delta) || configuration.delta <= 0)
        throw std::invalid_argument("Automated run requires a project, positive viewport, frame count and timestep");
    const auto resources = configuration.resourcesPath.empty() ? Platform::getResourcesPath() :
        configuration.resourcesPath;
    requireResources(resources);
    Platform::Desktop desktop(Ui::codeFontSize, resources, true);
    desktop.clearGraphicsErrors();
    if (configuration.beforeRenderer)
        configuration.beforeRenderer();
    auto renderer = std::make_unique<Render::ImageRenderer>(configuration.prepareShader);
    const auto supported = renderer->getSpirvSupported() && !configuration.forceSpirvUnsupported;
    if (configuration.reportSpirvCapability)
        configuration.reportSpirvCapability(supported);
    auto settings = configuration.settingsPath ?
        std::make_unique<ApplicationSettingsStorage>(*configuration.settingsPath) : nullptr;
    if (settings && !settings->getError().empty())
        throw std::runtime_error(settings->getError());
    const auto preference = settings ? settings->getSettings().spirvEnabled : configuration.spirvPreference;
    if (settings)
    {
        renderer->setSpirvOptimization(settings->getSettings().spirvOptimization);
        renderer->setSpirvDontInline(settings->getSettings().spirvDontInline);
        renderer->setSpirvDontUnroll(settings->getSettings().spirvDontUnroll);
    }
    renderer->setSpirvEnabled(effectiveSpirvMode(preference, configuration.spirvOverride, supported));
    desktop.requireNoGraphicsError();
    ProjectSession session(resources, configuration.projectPath);
    Playback playback(0);
    std::string diagnostic;
    std::vector<Render::ShaderDiagnostic> shaderDiagnostics;
    FrameLifecycle lifecycle(session, renderer, playback, diagnostic, shaderDiagnostics, true,
        configuration.videoInitializing ? &configuration.videoInitializing : nullptr, configuration.asynchronousVideo,
        configuration.asynchronousShaders);
    lifecycle.alwaysSaveIntermediates = settings && settings->getSettings().alwaysSaveIntermediates;
    auto input = configuration.input;
    auto keyboard = configuration.keyboard;
    input.width = configuration.width;
    input.height = configuration.height;
    for (int i = 0; i < configuration.frames; ++i)
    {
        const auto* action = static_cast<std::size_t>(i) < configuration.frameActions.size() ?
            &configuration.frameActions[i] : nullptr;
        if (action != nullptr && action->beforeFrame) action->beforeFrame();
        if (action != nullptr && action->waitForVideo && !lifecycle.waitUntilVideoReady())
            throw std::runtime_error("Video preparation failed");
        if (i == configuration.replaceProjectAtFrame)
        {
            session.open(configuration.replacementProjectPath);
            lifecycle.resetForProject(i * configuration.delta);
        }
        if (const auto compiled = lifecycle.beginFrame(); compiled && !*compiled)
        {
            if (configuration.asynchronousVideo && lifecycle.compilePending)
                diagnostic.clear();
            else if ((i != configuration.replaceProjectAtFrame || !configuration.expectReplacementCompileFailure) &&
                !(action && action->expectCompileFailure))
                throw std::runtime_error("Shader compilation failed: " + diagnostic);
            diagnostic.clear();
        }
        if (configuration.asynchronousShaders && (i == 0 || (action && action->waitForShader)))
        {
            const auto compiled = lifecycle.waitUntilShaderReady();
            if (compiled && !*compiled)
            {
                if (!(action && action->expectCompileFailure))
                    throw std::runtime_error("Shader compilation failed: " + diagnostic);
                diagnostic.clear();
            }
        }
        const auto now = i * configuration.delta;
        if (action != nullptr)
        {
            if (action->setAlwaysSaveIntermediates)
            {
                if (!settings)
                    throw std::invalid_argument("Automated preference change requires settings");
                lifecycle.setAlwaysSaveIntermediates(*settings, *action->setAlwaysSaveIntermediates);
            }
            if (action->edit)
                action->edit(session);
            if (action->reload)
            {
                if (session.getPath().empty())
                    throw std::runtime_error("Cannot reload a project without a path");
                session.open(session.getPath());
                lifecycle.resetForProject(now);
                if (const auto compiled = lifecycle.beginFrame(); compiled && !*compiled)
                    throw std::runtime_error("Shader compilation failed: " + diagnostic);
            }
            if (action->setSpirv && supported && *action->setSpirv != renderer->getSpirvEnabled())
            {
                if (settings)
                    (void)saveSpirvPreference(*settings, *action->setSpirv, supported, renderer->getSpirvEnabled());
                lifecycle.invalidatePreparation();
                renderer->setSpirvEnabled(*action->setSpirv);
                lifecycle.compilePending = true;
            }
            if (action->manualCompile)
            {
                const auto accepted = lifecycle.requestManualCompilation();
                if (action->manualCompileResult)
                    action->manualCompileResult(accepted);
            }
            if (action->cancelPendingCompile)
            {
                lifecycle.invalidatePreparation();
                lifecycle.compilePending = false;
                diagnostic.clear();
                shaderDiagnostics.clear();
            }
            if (action->mcpCompile)
            {
                lifecycle.requestMcpCompile(action->mcpCompile);
                static_cast<void>(lifecycle.beginFrame());
            }
            if (action->compile || action->requestCompile)
            {
                if (configuration.asynchronousShaders)
                {
                    lifecycle.compilePending = true;
                    const auto compiled = lifecycle.beginFrame();
                    if (compiled && !*compiled)
                    {
                        if (!action->expectCompileFailure)
                            throw std::runtime_error("Unexpected shader compilation failure: " + diagnostic);
                        diagnostic.clear();
                    }
                }
                else
                {
                    const auto compiled = action->requestCompile ? lifecycle.compileRequested() : lifecycle.compile();
                    if (action->expectCompilePending && (!lifecycle.compilePending || compiled))
                        throw std::runtime_error("Expected deferred compilation");
                    if (!action->expectCompilePending && compiled == action->expectCompileFailure)
                        throw std::runtime_error("Unexpected shader compilation result: " + diagnostic);
                    if (!compiled)
                        diagnostic.clear();
                }
            }
            if (action->width < 0 || action->height < 0 || (action->width == 0) != (action->height == 0))
                throw std::invalid_argument("Automated viewport dimensions must both be positive or both omitted");
            if (action->width > 0)
            {
                input.width = action->width;
                input.height = action->height;
            }
            if (action->restart)
            {
                playback.restart(now);
                lifecycle.resetSound();
                lifecycle.restartVideo();
                renderer->restart();
            }
            if (action->togglePause)
            {
                playback.togglePause(now);
                lifecycle.setPaused(playback.getPaused());
            }
            if (action->resumeOneFrame)
            {
                if (!playback.getPaused())
                    throw std::invalid_argument("Automated single-frame resume requires paused playback");
                playback.togglePause(now);
                lifecycle.setPaused(false);
            }
        }
        desktop.requireNoGraphicsError();
        const auto advanced = lifecycle.render(input, now, keyboard, configuration.date);
        if (action != nullptr && action->resumeOneFrame)
        {
            playback.togglePause(now);
            lifecycle.setPaused(true);
        }
        if (!advanced && !playback.getPaused())
            throw std::runtime_error("Shader frame could not be completed");
        if (configuration.asynchronousShaders && configuration.asynchronousVideo && lifecycle.compilePending)
            diagnostic.clear();
        if (action != nullptr && action->observeCompilationOutput)
            action->observeCompilationOutput(lifecycle.compilationOutput);
        if (!diagnostic.empty())
            throw std::runtime_error("Sound playback failed: " + diagnostic);
        if (action != nullptr && action->observeCompilationState)
            action->observeCompilationState(lifecycle.getCompilationState());
        if (action != nullptr && action->observeProjectDirty)
            action->observeProjectDirty(session.isDirty());
        if (configuration.frameImages != nullptr)
        {
            auto image = Render::CapturedImage {};
            auto error = std::string {};
            if (!renderer->capture(Render::CaptureTarget::Image, 1.0, image, error))
                throw std::runtime_error("Image capture failed: " + error);
            configuration.frameImages->emplace_back(std::move(image));
        }
        if (configuration.audioSamples && configuration.audioFramesPerFrame > 0)
        {
            const auto requestedFrames = i == configuration.audioUnderrunAtFrame ? configuration.audioUnderrunFrames :
                configuration.audioFramesPerFrame;
            auto samples = std::vector<float>(static_cast<std::size_t>(requestedFrames) *
                Audio::channelCount);
            if (lifecycle.consumeSound(samples))
                configuration.audioSamples->insert(configuration.audioSamples->end(), samples.begin(), samples.end());
        }
        desktop.requireNoGraphicsError();
        std::fill_n(keyboard.begin() + Render::KeyboardWidth, Render::KeyboardWidth, 0);
        input.clicked = false;
    }
    Render::CapturedImage result;
    std::string error;
    if (!renderer->capture(Render::CaptureTarget::Image, 1.0, result, error))
        throw std::runtime_error("Image capture failed: " + error);
    return result;
}

void runApplication(
    const char* projectPath, const bool mcpEnabled, const int mcpPort, const std::string& mcpToken,
    const std::optional<bool> spirvOverride)
{
    const auto resources = Platform::getResourcesPath();
    requireResources(resources);
    Platform::Desktop desktop(Ui::codeFontSize, resources);
    auto renderer = std::make_unique<Render::ImageRenderer>();
    ProjectSession session(resources, projectPath != nullptr ? projectPath : "");
    Platform::ChannelThumbnails thumbnails;
    for (std::size_t i = 0; i < session.getAssets().size(); ++i)
        session.setAssetDimensions(i, thumbnails.add(session.getAssets()[i]));
    GitGutter gitGutter;
    Ui::Workspace workspace(session.getProject(), desktop.getCodeFont(), loadDefaultBufferSource(resources),
        loadDefaultCubeSource(resources), loadDefaultSoundSource(resources),
        loadDefaultVolumeSource(resources),
        [&](const Project::SourceId id, const std::string& text)
        {
            gitGutter.sourceEdited(id, text, GitGutter::Clock::now());
        });
    Playback playback(desktop.getTime());
    Ui::WorkspaceActions actions;
    std::string diagnostic;
    std::vector<Render::ShaderDiagnostic> shaderDiagnostics;
    bool compileCurrent = false;
    std::string projectError;
    FrameLifecycle lifecycle(session, renderer, playback, diagnostic, shaderDiagnostics);
    auto& compilePending = lifecycle.compilePending;
    bool shortcutCompilePending = false;
    bool shortcutRequestedThisFrame = false;
    double compileFlashUntil = 0;
    bool compileFlashSuccess = false;
    double saveFlashUntil = 0;
    bool toggleFullscreen = false;
    std::optional<bool> mcpEnabledRequest;
    std::optional<bool> browserBridgeEnabledRequest;

    std::filesystem::path settingsPath;
    try
    {
        settingsPath = defaultSettingsPath();
    }
    catch (const std::exception& error)
    {
        std::cerr << "Cannot resolve application settings: " << error.what() << '\n';
    }
    ApplicationSettingsStorage settingsStorage(settingsPath);
    if (!settingsStorage.getError().empty())
    {
        projectError = settingsStorage.getError();
        std::cerr << projectError << '\n';
        actions.showError = true;
        actions.projectErrorOpen = true;
    }

    const auto spirvSupported = renderer->getSpirvSupported();
    const auto initialSpirv = effectiveSpirvMode(settingsStorage.getSettings().spirvEnabled, spirvOverride,
        spirvSupported);
    renderer->setSpirvOptimization(settingsStorage.getSettings().spirvOptimization);
    renderer->setSpirvDontInline(settingsStorage.getSettings().spirvDontInline);
    renderer->setSpirvDontUnroll(settingsStorage.getSettings().spirvDontUnroll);
    lifecycle.alwaysSaveIntermediates = settingsStorage.getSettings().alwaysSaveIntermediates;
    renderer->setSpirvEnabled(initialSpirv);
    if (spirvOverride == true && !spirvSupported)
        std::cerr << "SPIR-V compilation is unavailable; using GLSL\n";

    BrowserImport browserImport(session);
    std::optional<std::uint64_t> browserImportToken;
    BrowserBridge::Server browserBridge;
    (void)browserBridge.start();

    McpRuntime mcpRuntime(mcpPort, mcpToken, settingsStorage.getSettings().appImageEnabled);
    if (mcpEnabled)
        mcpRuntime.start();

    const auto reportProjectError = [&](const std::exception& error)
    {
        projectError = error.what();
        std::cerr << projectError << '\n';
        actions.showError = true;
        actions.projectErrorOpen = true;
    };
    const auto setAppImageEnabled = [&](const bool enabled)
    {
        try
        {
            auto settings = settingsStorage.getSettings();
            settings.appImageEnabled = enabled;
            settingsStorage.save(settings);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
        mcpRuntime.setAppImageEnabled(enabled);
    };
    const auto setLoadExternalChanges = [&](const bool enabled)
    {
        try
        {
            auto settings = settingsStorage.getSettings();
            settings.loadExternalChanges = enabled;
            settingsStorage.save(settings);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
        }
    };
    const auto setSpirvEnabled = [&](const bool enabled)
    {
        try
        {
            if (!saveSpirvPreference(settingsStorage, enabled, spirvSupported, renderer->getSpirvEnabled()))
                return;
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
        lifecycle.invalidatePreparation();
        shortcutCompilePending = false;
        renderer->setSpirvEnabled(enabled);
        compilePending = true;
        compileCurrent = false;
    };
    const auto setSpirvOptimization = [&](const Render::SpirvOptimization optimization)
    {
        if (!renderer->getSpirvEnabled() || renderer->getSpirvOptimization() == optimization)
            return;
        try
        {
            auto settings = settingsStorage.getSettings();
            settings.spirvOptimization = optimization;
            settingsStorage.save(settings);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
        renderer->setSpirvOptimization(optimization);
        lifecycle.invalidatePreparation();
        shortcutCompilePending = false;
        compilePending = true;
        compileCurrent = false;
    };
    const auto setSpirvDontInline = [&](const bool enabled)
    {
        if (!renderer->getSpirvEnabled() || renderer->getSpirvDontInline() == enabled)
            return;
        try
        {
            auto settings = settingsStorage.getSettings();
            settings.spirvDontInline = enabled;
            settingsStorage.save(settings);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
        renderer->setSpirvDontInline(enabled);
        lifecycle.invalidatePreparation();
        shortcutCompilePending = false;
        compilePending = true;
        compileCurrent = false;
    };
    const auto setSpirvDontUnroll = [&](const bool enabled)
    {
        if (!renderer->getSpirvEnabled() || renderer->getSpirvDontUnroll() == enabled)
            return;
        try
        {
            auto settings = settingsStorage.getSettings();
            settings.spirvDontUnroll = enabled;
            settingsStorage.save(settings);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
        renderer->setSpirvDontUnroll(enabled);
        lifecycle.invalidatePreparation();
        shortcutCompilePending = false;
        compilePending = true;
        compileCurrent = false;
    };
    const auto setAlwaysSaveIntermediates = [&](const bool enabled)
    {
        try
        {
            lifecycle.setAlwaysSaveIntermediates(settingsStorage, enabled);
        }
        catch (const std::exception& error)
        {
            reportProjectError(std::runtime_error(std::string("Cannot save application settings: ") + error.what()));
            return;
        }
    };
    bool lastSaveFailed = false;
    const auto save = [&](const bool saveAs)
    {
        lastSaveFailed = false;
        try
        {
            const auto path = saveAs || session.getPath().empty()
                ? desktop.chooseProjectPath(true, session.getPath())
                : session.getPath();
            if (path.empty())
                return false;
            const auto previousPath = session.getPath();
            saveProject(session, path, false);
            if (session.getPath() != previousPath)
                gitGutter.reset();
            return true;
        }
        catch (const std::exception& error)
        {
            lastSaveFailed = true;
            reportProjectError(error);
            return false;
        }
    };
    const auto open = [&]
    {
        try
        {
            const auto path = desktop.chooseProjectPath(false, session.getPath());
            if (path.empty())
                return false;
            openProject(session, path, true, false);
            return true;
        }
        catch (const std::exception& error)
        {
            reportProjectError(error);
            return false;
        }
    };
    const auto resetForProject = [&]
    {
        const auto catalogSize = session.getCatalog().size();
        thumbnails.truncate(catalogSize);
        for (std::size_t i = catalogSize; i < session.getAssets().size(); ++i)
            session.setAssetDimensions(i, thumbnails.add(session.getAssets()[i]));
        workspace.resetEditors();
        gitGutter.reset();
        lifecycle.resetForProject(desktop.getTime());
        shortcutCompilePending = false;
        compileCurrent = false;
    };
    const auto renderPreview = [&](const PreviewInput& input) -> unsigned
    {
        if (lifecycle.render(input, desktop.getTime(), desktop.getKeyboard().snapshot()))
            desktop.clearPressedKeys();
        return input.width > 0 && input.height > 0 ? renderer->getTexture() : 0;
    };
    const auto channelPreview = [&](const Project::ProjectChannel& channel) -> unsigned
    {
        if (channel.source == Project::ChannelSource::Buffer)
            return renderer->getBufferTexture(channel.buffer);
        if (channel.source != Project::ChannelSource::Texture2D && channel.source != Project::ChannelSource::Cubemap &&
            channel.source != Project::ChannelSource::Volume && channel.source != Project::ChannelSource::Video)
            return 0;

        try
        {
            const auto resolved = Assets::resolveChannelAsset(channel, session.getCatalog(), session.getPath());
            const auto& assets = session.getAssets();
            const auto found = std::ranges::find_if(assets, [&](const Assets::ChannelAsset& asset)
            {
                return asset.path == resolved.path && asset.kind == resolved.kind && asset.isVideo == resolved.isVideo;
            });
            if (found != assets.end())
                return thumbnails.getTexture(static_cast<std::size_t>(found - assets.begin()));
        }
        catch (const std::exception&)
        {
            // Projects validate supported bindings before replacing the current project.
        }
        return 0;
    };

    const auto updateChannel = [&](const std::string_view pass, const int index, const ChannelPatch& patch)
    {
        const auto previousSize = session.getAssets().size();
        const bool changed = session.updateChannel(pass, index, patch);
        if (changed)
        {
            lifecycle.invalidatePreparation();
            shortcutCompilePending = false;
        }
        for (auto i = previousSize; i < session.getAssets().size(); ++i)
            session.setAssetDimensions(i, thumbnails.add(session.getAssets()[i]));
        return changed;
    };

    const auto requestManualCompile = [&]
    {
        if (!lifecycle.requestManualCompilation())
            return false;
        shortcutCompilePending = true;
        return true;
    };

    Ui::WorkspaceFrame frame {
        .titleFont = desktop.getTitleFont(),
        .assets = session.getAssets(),
        .gitMarkers = gitGutter.getMarkers(),
        .catalogSize = session.getCatalog().size(),
        .diagnostic = diagnostic,
        .compilationOutput = lifecycle.compilationOutput,
        .shaderDiagnostics = shaderDiagnostics,
        .processedDuration = lifecycle.processedDuration,
        .driverDuration = lifecycle.driverDuration,
        .compileCurrent = compileCurrent,
        .projectError = projectError,
        .actions = actions,
        .fullscreen = false,
        .focused = true,
        .mcpStatus = Ui::McpStatus::Disabled,
        .mcpPort = mcpPort,
        .browserBridgeEnabled = false,
        .appImageEnabled = settingsStorage.getSettings().appImageEnabled,
        .loadExternalChanges = settingsStorage.getSettings().loadExternalChanges,
        .spirvSupported = spirvSupported,
        .spirvEnabled = renderer->getSpirvEnabled(),
        .spirvOptimization = renderer->getSpirvOptimization(),
        .spirvDontInline = settingsStorage.getSettings().spirvDontInline,
        .spirvDontUnroll = settingsStorage.getSettings().spirvDontUnroll,
        .alwaysSaveIntermediates = settingsStorage.getSettings().alwaysSaveIntermediates,
        .paused = playback.getPaused(),
        .muted = lifecycle.getMuted(),
        .playbackFrame = playback.getFrame(),
        .getGpuFrameTimeMs = [&] { return renderer->getGpuFrameTimeMs(); },
        .compileFlashUntil = compileFlashUntil,
        .saveFlashUntil = saveFlashUntil,
        .compileFlashSuccess = compileFlashSuccess,
        .compilePending = compilePending,
        .getCompilationState = [&] { return lifecycle.getCompilationState(); },
        .requestManualCompile = requestManualCompile,
        .toggleFullscreen = toggleFullscreen,
        .save = save,
        .setMcpEnabled = [&](const bool enabled) { mcpEnabledRequest = enabled; },
        .setBrowserBridgeEnabled = [&](const bool enabled) { browserBridgeEnabledRequest = enabled; },
        .setAppImageEnabled = setAppImageEnabled,
        .setLoadExternalChanges = setLoadExternalChanges,
        .setSpirvEnabled = setSpirvEnabled,
        .setSpirvOptimization = setSpirvOptimization,
        .setSpirvDontInline = setSpirvDontInline,
        .setSpirvDontUnroll = setSpirvDontUnroll,
        .setAlwaysSaveIntermediates = setAlwaysSaveIntermediates,
        .renderPreview = renderPreview,
        .channelPreview = channelPreview,
        .catalogPreview = [&](const std::size_t index) { return thumbnails.getTexture(index); },
        .updateChannel = [&](const std::string_view pass, const int index, const ChannelPatch& patch)
        {
            try
            {
                return updateChannel(pass, index, patch);
            }
            catch (const std::exception& error)
            {
                projectError = error.what();
                actions.showError = true;
                actions.projectErrorOpen = true;
                return false;
            }
        },
        .removePass = [&](const std::string_view pass) { session.removePass(pass); },
        .invalidateShaderPreparation = [&]
        {
            lifecycle.invalidatePreparation();
            shortcutCompilePending = false;
        },
        .cancelShaderPreparation = [&]
        {
            lifecycle.invalidatePreparation();
            if (!shortcutRequestedThisFrame)
            {
                compilePending = false;
                shortcutCompilePending = false;
            }
        },
        .restart = [&]
        {
            playback.restart(desktop.getTime());
            lifecycle.resetSound();
            lifecycle.restartVideo();
            renderer->restart();
        },
        .togglePause = [&]
        {
            playback.togglePause(desktop.getTime());
            lifecycle.setPaused(playback.getPaused());
        },
        .toggleMute = [&] { lifecycle.toggleMute(); },
        .now = [&] { return desktop.getTime(); }
    };

    ProjectFileWatcher fileWatcher;
    ExternalChanges externalChanges(session);
    auto watchedGeneration = fileWatcher.setFiles(externalChanges.getAcknowledged());

    while (true)
    {
        desktop.pollEvents();
        if (externalChanges.synchronize())
        {
            watchedGeneration = fileWatcher.setFiles(externalChanges.getAcknowledged());
            actions.externalChangeActive = false;
            actions.externalChangeDecision.reset();
        }
        if (!actions.externalChangeActive && !actions.externalChangeDecision)
            if (const auto batch = fileWatcher.takeChanges(); batch && batch->generation == watchedGeneration)
                externalChanges.submit(batch->files);

        auto decision = std::exchange(actions.externalChangeDecision, std::nullopt);
        if (externalChanges.hasPending() && !actions.externalChangeActive)
        {
            const auto changes = externalChanges.getChanges();
            const auto modalBusy = actions.confirmAction != Ui::ProjectAction::None || actions.showConfirm ||
                (!decision && actions.pendingAction != Ui::ProjectAction::None) || actions.projectErrorOpen ||
                browserImport.isPending() || browserImportToken.has_value();
            if (changes.empty())
                externalChanges.discardPending();
            else if (!modalBusy)
            {
                const auto conflict = externalChanges.hasConflict(changes);
                auto selected = ExternalChangesDecision::None;
                if (decision == Ui::ExternalChangeDecision::No)
                    selected = ExternalChangesDecision::No;
                else if (decision == Ui::ExternalChangeDecision::Yes)
                    selected = ExternalChangesDecision::Yes;
                else if (decision == Ui::ExternalChangeDecision::AlwaysLoad)
                    selected = ExternalChangesDecision::AlwaysLoad;
                const auto action = externalChanges.getAction(settingsStorage.getSettings().loadExternalChanges,
                    selected, actions.externalChangeConflict);
                if (action == ExternalChangesAction::Confirm)
                {
                    actions.externalChangeFiles.clear();
                    for (const auto& file : changes)
                        actions.externalChangeFiles.emplace_back(Project::pathUtf8(file.path));
                    actions.externalChangeConflict = conflict;
                    actions.externalChangeAllowAlways = !settingsStorage.getSettings().loadExternalChanges;
                    actions.externalChangeActive = true;
                    actions.showExternalChanges = true;
                    desktop.requestAttention();
                }
                else if (action == ExternalChangesAction::Acknowledge)
                    externalChanges.acknowledge();
                else if (action == ExternalChangesAction::Apply)
                {
                    auto current = true;
                    for (const auto& file : changes)
                    {
                        const auto revision = readFileRevision(file.path);
                        if (!revision || *revision != file)
                        {
                            current = false;
                            break;
                        }
                    }
                    if (current)
                    {
                        if (selected == ExternalChangesDecision::AlwaysLoad)
                            setLoadExternalChanges(true);
                        try
                        {
                            if (std::ranges::any_of(changes, [&](const auto& file)
                                { return file.path == session.getPath(); }))
                            {
                                reloadProject(session, true);
                                resetForProject();
                            }
                            else
                            {
                                for (const auto& file : changes)
                                    if (!file.contents || !externalChanges.sourceIdForPath(file.path))
                                        throw std::runtime_error("Cannot load shader source: " +
                                                                 Project::pathUtf8(file.path));
                                for (const auto& file : changes)
                                {
                                    const auto id = *externalChanges.sourceIdForPath(file.path);
                                    session.acceptSourceRevision(id, *file.contents);
                                    workspace.syncEditor(id);
                                    gitGutter.sourceEdited(id, *file.contents, GitGutter::Clock::now());
                                }
                                lifecycle.invalidatePreparation();
                                shortcutCompilePending = false;
                                diagnostic.clear();
                                shaderDiagnostics.clear();
                                compileCurrent = false;
                                compilePending = true;
                            }
                            externalChanges.acknowledge();
                        }
                        catch (const std::exception& error)
                        {
                            externalChanges.fail();
                            reportProjectError(error);
                        }
                    }
                    else
                    {
                        watchedGeneration = fileWatcher.setFiles(externalChanges.getAcknowledged());
                        externalChanges.discardPending();
                    }
                }
            }
        }
        if (!desktop.focused())
            playback.finishDrag();
        if (std::exchange(toggleFullscreen, false))
        {
            desktop.toggleFullscreen();
            playback.finishDrag();
        }
        const auto fullscreen = desktop.isFullscreen();
        if (desktop.shouldClose())
        {
            desktop.clearCloseRequest();
            actions.pendingAction = Ui::ProjectAction::Close;
        }
        const auto pending = actions.externalChangeActive ? Ui::ProjectAction::None :
            std::exchange(actions.pendingAction, Ui::ProjectAction::None);
        if (pending != Ui::ProjectAction::None && !browserImport.isPending())
        {
            if (session.isDirty())
            {
                actions.showConfirm = true;
                actions.confirmAction = pending;
            }
            else
                actions.confirmedAction = pending;
        }
        const auto confirmed = std::exchange(actions.confirmedAction, Ui::ProjectAction::None);
        if (confirmed == Ui::ProjectAction::Close)
            break;
        if (confirmed == Ui::ProjectAction::Open && open())
            resetForProject();
        if (confirmed == Ui::ProjectAction::New)
        {
            try
            {
                session.create();
                resetForProject();
            }
            catch (const std::exception& error)
            {
                reportProjectError(error);
            }
        }
        const auto finishBrowserImport = [&](const BrowserImportChoice choice)
        {
            if (!browserImportToken)
                return;
            try
            {
                const auto result = browserImport.finish(choice, [&]
                {
                    if (save(true)) return BrowserImportResult::Success;
                    return lastSaveFailed ? BrowserImportResult::Error : BrowserImportResult::Cancelled;
                });
                if (result == BrowserImportResult::Success)
                    resetForProject();
                const auto status = result == BrowserImportResult::Success ? "success" :
                    result == BrowserImportResult::Cancelled ? "cancelled" : "error";
                browserBridge.respond(*browserImportToken, status);
            }
            catch (const std::exception& error)
            {
                browserImport.cancel();
                std::cerr << "Browser Bridge: cannot finish project import: " << error.what() << '\n';
                browserBridge.respond(*browserImportToken, "error", "Cannot finish project import");
            }
            browserImportToken.reset();
        };
        if (actions.browserImportChoice)
        {
            const auto choice = *actions.browserImportChoice;
            actions.browserImportChoice.reset();
            finishBrowserImport(choice);
        }
        frame.browserBridgeEnabled = browserBridge.isRunning();
        if (const auto request = browserBridge.takeRequest())
        {
            if (browserImportToken || actions.externalChangeActive || actions.confirmAction != Ui::ProjectAction::None ||
                actions.showConfirm || actions.projectErrorOpen)
                browserBridge.respond(request->token, "error", "Application has a modal operation in progress");
            else if (const auto result = handleBrowserImportRequest(browserImport, browserBridge, *request,
                resetForProject))
            {
                if (*result)
                {
                    desktop.requestAttention();
                    browserImportToken = request->token;
                    actions.confirmAction = Ui::ProjectAction::BrowserImport;
                    actions.showConfirm = true;
                }
            }
        }
        mcpRuntime.update();
        if (auto* dispatcher = mcpRuntime.getDispatcher(); dispatcher != nullptr)
        dispatcher->drainDeferred([&](const Mcp::Command& command, Mcp::Dispatcher::Completion completion)
            -> std::optional<Mcp::DispatchResult>
        {
            if (actions.externalChangeActive || actions.confirmAction != Ui::ProjectAction::None ||
                actions.showConfirm || actions.projectErrorOpen)
                throw std::runtime_error("Application has a modal operation in progress");
            if (command.type == Mcp::Command::Type::Status)
                return static_cast<Mcp::DispatchResult>(std::string("Fragmentoy is running"));
            Mcp::DispatchResult result;
            if (command.type == Mcp::Command::Type::GetBufferImage)
            {
                renderer->capture(command.target, command.scale, result.image, result.error);
                return result;
            }
            if (command.type == Mcp::Command::Type::GetProject)
                result.value = Project::serializeProjectSnapshot(session.getProject());
            else if (command.type == Mcp::Command::Type::ControlPasses)
            {
                if (command.passAction == Mcp::Command::PassAction::Add)
                    workspace.addPass(command.pass);
                else if (command.passAction == Mcp::Command::PassAction::Remove)
                {
                    session.removePass(command.pass);
                    workspace.passRemoved(command.pass);
                }
                if (command.passAction != Mcp::Command::PassAction::List)
                {
                    lifecycle.invalidatePreparation();
                    shortcutCompilePending = false;
                    compilePending = true;
                }
                result.passes = listPasses(session.getProject());
            }
            else if (command.type == Mcp::Command::Type::ControlChannel)
            {
                if (command.channelAction == Mcp::Command::ChannelAction::Set)
                    compilePending |= updateChannel(command.pass, command.channel, command.channelPatch);
                else if (command.channelAction == Mcp::Command::ChannelAction::Remove)
                {
                    ChannelPatch patch;
                    patch.source = ChannelSourceValue {};
                    compilePending |= updateChannel(command.pass, command.channel, patch);
                }
                result.channel = getChannel(session.getProject(), command.pass, command.channel);
                result.samplerApplicability = samplerApplicability(result.channel.source);
            }
            else if (command.type == Mcp::Command::Type::SetShaderCode)
            {
                const auto index = setShaderSource(session.getProject(), command.pass, command.code);
                lifecycle.invalidatePreparation();
                workspace.syncEditor(index);
                diagnostic.clear();
                shaderDiagnostics.clear();
                compileCurrent = false;
                compilePending = false;
                shortcutCompilePending = false;
            }
            else if (command.type == Mcp::Command::Type::Compile)
            {
                lifecycle.requestMcpCompile(std::move(completion));
                compileCurrent = false;
                shortcutCompilePending = false;
                return std::nullopt;
            }
            else if (command.type == Mcp::Command::Type::Open || command.type == Mcp::Command::Type::Reload ||
                     command.type == Mcp::Command::Type::Save)
            {
                const auto path = std::filesystem::path(std::u8string(command.path.begin(), command.path.end()));
                if (command.type == Mcp::Command::Type::Open || command.type == Mcp::Command::Type::Reload)
                {
                    if (command.type == Mcp::Command::Type::Open)
                        openProject(session, path, command.discardUnsaved);
                    else
                        reloadProject(session, command.discardUnsaved);
                    resetForProject();
                }
                else
                    saveProject(session, path);
            }
            else
                throw std::runtime_error("Unknown command");
            const auto pathBytes = session.getPath().generic_u8string();
            result.path.assign(pathBytes.begin(), pathBytes.end());
            result.dirty = session.isDirty();
            return result;
        });
        {
            if (const auto result = lifecycle.beginFrame())
            {
                compileCurrent = !compilePending;
                if (std::exchange(shortcutCompilePending, false))
                {
                    compileFlashSuccess = *result;
                    compileFlashUntil = desktop.getTime() + 1.0;
                }
            }
            else if (lifecycle.getCompilationState() == CompilationState::Running ||
                lifecycle.getCompilationState() == CompilationState::Pending)
                compileCurrent = false;
        }

        desktop.beginFrame();
        shortcutRequestedThisFrame = false;
        const auto shortcuts = Ui::getWorkspaceShortcuts();
        if (fullscreen && shortcuts.escape)
            toggleFullscreen = true;
        const auto modalOpen = actions.externalChangeActive || actions.confirmAction != Ui::ProjectAction::None ||
            actions.showConfirm || actions.projectErrorOpen;
        if (!modalOpen)
        {
            if (shortcuts.newProject)
                actions.pendingAction = Ui::ProjectAction::New;
            if (shortcuts.open)
                actions.pendingAction = Ui::ProjectAction::Open;
            if (shortcuts.save && save(false))
                saveFlashUntil = desktop.getTime() + 1.0;
            if (shortcuts.togglePause)
                frame.togglePause();
            if (shortcuts.toggleMute)
                frame.toggleMute();
            if (shortcuts.restart)
                frame.restart();
            if (shortcuts.compile && requestManualCompile())
                shortcutRequestedThisFrame = true;
        }

        gitGutter.update(session.getPath(), session.getProject(), GitGutter::Clock::now(), desktop.focused());
        frame.fullscreen = fullscreen;
        frame.focused = desktop.focused();
        frame.muted = lifecycle.getMuted();
        frame.spirvEnabled = renderer->getSpirvEnabled();
        frame.spirvOptimization = renderer->getSpirvOptimization();
        const auto mcpStatus = mcpRuntime.getStatus();
        frame.mcpStatus = mcpStatus == McpRuntime::Status::Disabled ? Ui::McpStatus::Disabled :
            mcpStatus == McpRuntime::Status::Failed ? Ui::McpStatus::Failed :
            mcpStatus == McpRuntime::Status::Stopping ? Ui::McpStatus::Stopping : Ui::McpStatus::Enabled;
        frame.processedDuration = lifecycle.processedDuration;
        frame.driverDuration = lifecycle.driverDuration;
        frame.compileFlashSuccess = compileFlashSuccess;
        workspace.drawFrame(frame);
        desktop.setProjectTitle(session.getPath(), session.isDirty());
        desktop.present([&]
        {
            if (auto* dispatcher = mcpRuntime.getDispatcher(); dispatcher != nullptr)
            dispatcher->drainCaptures([&](const Mcp::Command&) -> Mcp::DispatchResult
            {
                Mcp::DispatchResult result;
                desktop.captureFramebuffer(result.image, result.error);
                return result;
            });
        });
        if (browserBridgeEnabledRequest.has_value())
        {
            if (!browserImport.isPending())
            {
                if (*browserBridgeEnabledRequest) (void)browserBridge.start();
                else browserBridge.stop();
            }
            browserBridgeEnabledRequest.reset();
        }
        if (mcpEnabledRequest.has_value())
        {
            if (*mcpEnabledRequest)
                mcpRuntime.start();
            else
                mcpRuntime.stop();
            mcpEnabledRequest.reset();
        }
    }
}
} // namespace Ftoy::App
