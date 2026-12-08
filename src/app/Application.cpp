#include <algorithm>
#include <array>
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

#include "app/ApplicationSettings.hpp"
#include "app/GitGutter.hpp"
#include "app/McpRuntime.hpp"
#include "app/Playback.hpp"
#include "app/ProjectOperations.hpp"
#include "app/ProjectSession.hpp"
#include "app/SoundPlayback.hpp"
#include "mcp/Dispatcher.hpp"
#include "platform/ChannelThumbnails.hpp"
#include "platform/Desktop.hpp"
#include "project/ProjectFile.hpp"
#include "render/ImageRenderer.hpp"
#include "ui/Workspace.hpp"

#include "Application.hpp"


namespace app
{
static bool compileProject(ProjectSession& session, render::ImageRenderer& renderer, std::string& diagnostic,
    std::vector<render::ShaderDiagnostic>& shaderDiagnostics)
{
    try
    {
        return renderer.compile(session.prepareRenderProject(), diagnostic, &shaderDiagnostics);
    }
    catch (const std::exception& error)
    {
        shaderDiagnostics.clear();
        diagnostic = error.what();
        std::cerr << diagnostic << '\n';
        return false;
    }
}

static bool executeFrame(render::ImageRenderer& renderer, Playback& playback, SoundPlayback& sound,
    std::string& diagnostic, const PreviewInput input,
    const double now, const decltype(render::ImageFrame::keyboard)& keyboard,
    const std::optional<std::array<float, 4>>& date = std::nullopt)
{
    playback.setKeyboard(keyboard);
    const auto& frame = playback.prepareFrame(input, now, date);
    if (input.width <= 0 || input.height <= 0)
        return false;
    if (!renderer.render(input.width, input.height, frame, !playback.getPaused(),
        [&] { sound.service(renderer, frame, diagnostic); }))
        return false;
    playback.advanceFrame();
    return true;
}

class FrameLifecycle
{
public:
    FrameLifecycle(ProjectSession& session, std::unique_ptr<render::ImageRenderer>& renderer,
        Playback& playback, std::string& diagnostic, std::vector<render::ShaderDiagnostic>& shaderDiagnostics,
        const bool deterministic = false)
        : session(session), renderer(renderer), playback(playback), diagnostic(diagnostic),
          shaderDiagnostics(shaderDiagnostics), sound(deterministic)
    {
    }

    std::optional<bool> beginFrame()
    {
        if (!std::exchange(compilePending, false))
            return std::nullopt;
        return compile();
    }

    bool compile()
    {
        const auto result = compileProject(session, *renderer, diagnostic, shaderDiagnostics);
        if (result)
            sound.publish(session.getProject().sound.has_value(), *renderer);
        return result;
    }

    void resetSound()
    {
        sound.reset(*renderer);
    }

    void resetForProject(const double now)
    {
        sound.publish(false, *renderer);
        renderer = std::make_unique<render::ImageRenderer>();
        playback.resetForProject(now);
        static_cast<void>(sound.setPaused(false));
        compilePending = true;
        diagnostic.clear();
        shaderDiagnostics.clear();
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

    bool render(const PreviewInput input, const double now, const decltype(render::ImageFrame::keyboard)& keyboard,
        const std::optional<std::array<float, 4>>& date = std::nullopt)
    {
        return executeFrame(*renderer, playback, sound, diagnostic, input, now, keyboard, date);
    }

    bool compilePending = true;

private:
    ProjectSession& session;
    std::unique_ptr<render::ImageRenderer>& renderer;
    Playback& playback;
    std::string& diagnostic;
    std::vector<render::ShaderDiagnostic>& shaderDiagnostics;
    SoundPlayback sound;
};

render::CapturedImage runAutomated(const AutomatedRun& configuration)
{
    if (configuration.projectPath.empty() || configuration.width <= 0 || configuration.height <= 0 ||
        configuration.frames <= 0 || configuration.audioFramesPerFrame < 0 || configuration.audioUnderrunFrames < 0 ||
        (configuration.replaceProjectAtFrame >= 0 && configuration.replacementProjectPath.empty()) ||
        !std::isfinite(configuration.delta) || configuration.delta <= 0)
        throw std::invalid_argument("Automated run requires a project, positive viewport, frame count and timestep");
    platform::Desktop desktop(ui::codeFontSize, true);
    desktop.clearGraphicsErrors();
    auto renderer = std::make_unique<render::ImageRenderer>();
    desktop.requireNoGraphicsError();
    ProjectSession session(FRAGMENTOY_RESOURCES, configuration.projectPath);
    Playback playback(0);
    std::string diagnostic;
    std::vector<render::ShaderDiagnostic> shaderDiagnostics;
    FrameLifecycle lifecycle(session, renderer, playback, diagnostic, shaderDiagnostics, true);
    auto input = configuration.input;
    auto keyboard = configuration.keyboard;
    input.width = configuration.width;
    input.height = configuration.height;
    for (int i = 0; i < configuration.frames; ++i)
    {
        if (i == configuration.replaceProjectAtFrame)
        {
            session.open(configuration.replacementProjectPath);
            lifecycle.resetForProject(i * configuration.delta);
        }
        if (const auto compiled = lifecycle.beginFrame(); compiled && !*compiled)
            throw std::runtime_error("Shader compilation failed: " + diagnostic);
        desktop.requireNoGraphicsError();
        if (!lifecycle.render(input, i * configuration.delta, keyboard, configuration.date))
            throw std::runtime_error("Shader frame could not be completed");
        if (!diagnostic.empty())
            throw std::runtime_error("Sound playback failed: " + diagnostic);
        if (configuration.audioSamples && configuration.audioFramesPerFrame > 0)
        {
            const auto requestedFrames = i == configuration.audioUnderrunAtFrame ? configuration.audioUnderrunFrames :
                configuration.audioFramesPerFrame;
            auto samples = std::vector<float>(static_cast<std::size_t>(requestedFrames) *
                audio::channelCount);
            if (lifecycle.consumeSound(samples))
                configuration.audioSamples->insert(configuration.audioSamples->end(), samples.begin(), samples.end());
        }
        desktop.requireNoGraphicsError();
        std::fill_n(keyboard.begin() + render::KeyboardWidth, render::KeyboardWidth, 0);
        input.clicked = false;
    }
    render::CapturedImage result;
    std::string error;
    if (!renderer->capture(render::CaptureTarget::Image, 1.0, result, error))
        throw std::runtime_error("Image capture failed: " + error);
    return result;
}

void runApplication(const char* projectPath, const bool mcpEnabled, const int mcpPort, const std::string& mcpToken)
{
    platform::Desktop desktop(ui::codeFontSize);
    auto renderer = std::make_unique<render::ImageRenderer>();
    ProjectSession session(FRAGMENTOY_RESOURCES, projectPath != nullptr ? projectPath : "");
    platform::ChannelThumbnails thumbnails;
    for (std::size_t i = 0; i < session.getAssets().size(); ++i)
        session.setAssetDimensions(i, thumbnails.add(session.getAssets()[i]));
    GitGutter gitGutter;
    ui::Workspace workspace(session.getProject(), desktop.getCodeFont(), loadDefaultBufferSource(FRAGMENTOY_RESOURCES),
        loadDefaultCubeSource(FRAGMENTOY_RESOURCES), loadDefaultSoundSource(FRAGMENTOY_RESOURCES),
        [&](const int index, const std::string& text)
        {
            gitGutter.sourceEdited(static_cast<std::size_t>(index), text, GitGutter::Clock::now());
        });
    Playback playback(desktop.getTime());
    ui::WorkspaceActions actions;
    std::string diagnostic;
    std::vector<render::ShaderDiagnostic> shaderDiagnostics;
    double compileDuration = 0.0;
    bool compileCurrent = false;
    std::string projectError;
    FrameLifecycle lifecycle(session, renderer, playback, diagnostic, shaderDiagnostics);
    auto& compilePending = lifecycle.compilePending;
    bool shortcutCompilePending = false;
    double compileFlashUntil = 0;
    bool compileFlashSuccess = false;
    double saveFlashUntil = 0;
    bool toggleFullscreen = false;
    std::optional<bool> mcpEnabledRequest;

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
    const auto save = [&](const bool saveAs)
    {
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
        compileCurrent = false;
    };
    const auto compile = [&]
    {
        return lifecycle.compile();
    };
    const auto renderPreview = [&](const PreviewInput input) -> unsigned
    {
        if (lifecycle.render(input, desktop.getTime(), desktop.getKeyboard().snapshot()))
            desktop.clearPressedKeys();
        return input.width > 0 && input.height > 0 ? renderer->getTexture() : 0;
    };
    const auto channelPreview = [&](const project::ProjectChannel& channel) -> unsigned
    {
        if (channel.source == project::ChannelSource::Buffer)
            return renderer->getBufferTexture(channel.buffer);
        if (channel.source != project::ChannelSource::Texture2D && channel.source != project::ChannelSource::Cubemap &&
            channel.source != project::ChannelSource::Volume)
            return 0;

        try
        {
            const auto resolved = assets::resolveChannelAsset(channel, session.getCatalog(), session.getPath());
            const auto& assets = session.getAssets();
            const auto found = std::ranges::find_if(assets, [&](const assets::ChannelAsset& asset)
            {
                return asset.path == resolved.path && asset.kind == resolved.kind;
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
        for (auto i = previousSize; i < session.getAssets().size(); ++i)
            session.setAssetDimensions(i, thumbnails.add(session.getAssets()[i]));
        return changed;
    };

    ui::WorkspaceFrame frame {
        .assets = session.getAssets(),
        .gitMarkers = gitGutter.getMarkers(),
        .catalogSize = session.getCatalog().size(),
        .diagnostic = diagnostic,
        .shaderDiagnostics = shaderDiagnostics,
        .compileDuration = compileDuration,
        .compileCurrent = compileCurrent,
        .projectError = projectError,
        .actions = actions,
        .fullscreen = false,
        .focused = true,
        .mcpStatus = ui::McpStatus::Disabled,
        .mcpPort = mcpPort,
        .appImageEnabled = settingsStorage.getSettings().appImageEnabled,
        .paused = playback.getPaused(),
        .playbackFrame = playback.getFrame(),
        .compileFlashUntil = compileFlashUntil,
        .saveFlashUntil = saveFlashUntil,
        .compileFlashSuccess = compileFlashSuccess,
        .compilePending = compilePending,
        .toggleFullscreen = toggleFullscreen,
        .save = save,
        .setMcpEnabled = [&](const bool enabled) { mcpEnabledRequest = enabled; },
        .setAppImageEnabled = setAppImageEnabled,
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
        .restart = [&]
        {
            playback.restart(desktop.getTime());
            lifecycle.resetSound();
            renderer->restart();
        },
        .togglePause = [&]
        {
            playback.togglePause(desktop.getTime());
            lifecycle.setPaused(playback.getPaused());
        },
        .now = [&] { return desktop.getTime(); }
    };

    while (true)
    {
        desktop.pollEvents();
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
            actions.pendingAction = ui::ProjectAction::Close;
        }
        const auto pending = std::exchange(actions.pendingAction, ui::ProjectAction::None);
        if (pending != ui::ProjectAction::None)
        {
            if (session.isDirty())
            {
                actions.showConfirm = true;
                actions.confirmAction = pending;
            }
            else
                actions.confirmedAction = pending;
        }
        const auto confirmed = std::exchange(actions.confirmedAction, ui::ProjectAction::None);
        if (confirmed == ui::ProjectAction::Close)
            break;
        if (confirmed == ui::ProjectAction::Open && open())
            resetForProject();
        if (confirmed == ui::ProjectAction::New)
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
        mcpRuntime.update();
        if (auto* dispatcher = mcpRuntime.getDispatcher(); dispatcher != nullptr)
        dispatcher->drain([&](const mcp::Command& command) -> mcp::DispatchResult
        {
            if (actions.confirmAction != ui::ProjectAction::None || actions.showConfirm || actions.projectErrorOpen)
                throw std::runtime_error("Application has a modal operation in progress");
            if (command.type == mcp::Command::Type::Status)
                return static_cast<mcp::DispatchResult>(std::string("Fragmentoy is running"));
            mcp::DispatchResult result;
            if (command.type == mcp::Command::Type::GetBufferImage)
            {
                renderer->capture(command.target, command.scale, result.image, result.error);
                return result;
            }
            if (command.type == mcp::Command::Type::GetProject)
                result.value = project::serializeProjectSnapshot(session.getProject());
            else if (command.type == mcp::Command::Type::ControlPasses)
            {
                if (command.passAction == mcp::Command::PassAction::Add)
                    workspace.addPass(command.pass);
                else if (command.passAction == mcp::Command::PassAction::Remove)
                {
                    session.removePass(command.pass);
                    workspace.passRemoved(command.pass);
                }
                if (command.passAction != mcp::Command::PassAction::List)
                    compilePending = true;
                result.passes = listPasses(session.getProject());
            }
            else if (command.type == mcp::Command::Type::ControlChannel)
            {
                if (command.channelAction == mcp::Command::ChannelAction::Set)
                    compilePending |= updateChannel(command.pass, command.channel, command.channelPatch);
                else if (command.channelAction == mcp::Command::ChannelAction::Remove)
                {
                    ChannelPatch patch;
                    patch.source = ChannelSourceValue {};
                    compilePending |= updateChannel(command.pass, command.channel, patch);
                }
                result.channel = getChannel(session.getProject(), command.pass, command.channel);
                result.samplerApplicability = samplerApplicability(result.channel.source);
            }
            else if (command.type == mcp::Command::Type::SetShaderCode)
            {
                const auto index = setShaderSource(session.getProject(), command.pass, command.code);
                workspace.syncEditor(index);
                diagnostic.clear();
                shaderDiagnostics.clear();
                compileCurrent = false;
                compilePending = false;
                shortcutCompilePending = false;
            }
            else if (command.type == mcp::Command::Type::Compile)
            {
                const auto started = desktop.getTime();
                result.success = compile();
                compileDuration = desktop.getTime() - started;
                compileCurrent = true;
                compilePending = false;
                shortcutCompilePending = false;
                result.value = diagnostic;
                constexpr std::array<const char*, 8> names {
                    "image", "bufferA", "bufferB", "bufferC", "bufferD", "common", "cubeA", "sound"};
                for (const auto& item : shaderDiagnostics)
                    result.diagnostics.push_back(
                        {names[static_cast<std::size_t>(item.source)], item.line, item.column, item.message});
            }
            else if (command.type == mcp::Command::Type::Open || command.type == mcp::Command::Type::Reload ||
                     command.type == mcp::Command::Type::Save)
            {
                const auto path = std::filesystem::path(std::u8string(command.path.begin(), command.path.end()));
                if (command.type == mcp::Command::Type::Open || command.type == mcp::Command::Type::Reload)
                {
                    if (command.type == mcp::Command::Type::Open)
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
        if (compilePending)
        {
            const auto started = desktop.getTime();
            const auto success = *lifecycle.beginFrame();
            compileDuration = desktop.getTime() - started;
            compileCurrent = true;
            if (std::exchange(shortcutCompilePending, false))
            {
                compileFlashSuccess = success;
                compileFlashUntil = desktop.getTime() + 1.0;
            }
        }

        desktop.beginFrame();
        const auto shortcuts = ui::getWorkspaceShortcuts();
        if (fullscreen && shortcuts.escape)
            toggleFullscreen = true;
        const auto modalOpen = actions.confirmAction != ui::ProjectAction::None ||
            actions.showConfirm || actions.projectErrorOpen;
        if (!modalOpen)
        {
            if (shortcuts.open)
                actions.pendingAction = ui::ProjectAction::Open;
            if (shortcuts.save && save(false))
                saveFlashUntil = desktop.getTime() + 1.0;
            if (shortcuts.togglePause)
                frame.togglePause();
            if (shortcuts.restart)
                frame.restart();
            if (shortcuts.compile)
            {
                compilePending = true;
                shortcutCompilePending = true;
            }
        }

        gitGutter.update(session.getPath(), session.getProject(), GitGutter::Clock::now(), desktop.focused());
        frame.fullscreen = fullscreen;
        frame.focused = desktop.focused();
        const auto mcpStatus = mcpRuntime.getStatus();
        frame.mcpStatus = mcpStatus == McpRuntime::Status::Disabled ? ui::McpStatus::Disabled :
            mcpStatus == McpRuntime::Status::Failed ? ui::McpStatus::Failed :
            mcpStatus == McpRuntime::Status::Stopping ? ui::McpStatus::Stopping : ui::McpStatus::Enabled;
        frame.compileDuration = compileDuration;
        frame.compileFlashSuccess = compileFlashSuccess;
        workspace.drawFrame(frame);
        desktop.setProjectTitle(session.getPath(), session.isDirty());
        desktop.present([&]
        {
            if (auto* dispatcher = mcpRuntime.getDispatcher(); dispatcher != nullptr)
            dispatcher->drainCaptures([&](const mcp::Command&) -> mcp::DispatchResult
            {
                mcp::DispatchResult result;
                desktop.captureFramebuffer(result.image, result.error);
                return result;
            });
        });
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
} // namespace app
