#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "App/ProjectOperations.hpp"
#include "Render/ImageRenderer.hpp"

namespace Ftoy::Mcp
{
struct Command
{
    enum class Type : uint8_t
    {
        Status,
        Open,
        Reload,
        Save,
        GetProject,
        SetShaderCode,
        ControlPasses,
        ControlChannel,
        Compile,
        GetBufferImage,
        GetAppImage
    };

    Type type;
    enum class PassAction : uint8_t { List, Add, Remove };
    PassAction passAction = PassAction::List;
    enum class ChannelAction : uint8_t { Get, Set, Remove };
    ChannelAction channelAction = ChannelAction::Get;
    int channel = 0;
    App::ChannelPatch channelPatch;
    std::string path;
    std::string pass;
    std::string code;
    bool discardUnsaved = false;
    Render::CaptureTarget target = Render::CaptureTarget::Image;
    double scale = 1.0;
    explicit Command(const Type type) : type(type) {}
};

struct DispatchResult
{
    struct Diagnostic
    {
        std::string source;
        std::size_t line = 0;
        std::size_t column = 0;
        std::string message;
    };
    std::string value;
    std::string error;
    std::string path;
    bool dirty = false;
    bool success = false;
    std::vector<Diagnostic> diagnostics;
    std::vector<std::string> passes;
    Project::ProjectChannel channel;
    App::SamplerApplicability samplerApplicability;
    Render::CapturedImage image;
    DispatchResult() = default;
    explicit DispatchResult(std::string value) : value(std::move(value)) {}
    DispatchResult(std::string value, std::string error) : value(std::move(value)), error(std::move(error)) {}
};

// The producer waits for a result; only the application thread drains commands.
class Dispatcher
{
public:
    explicit Dispatcher(std::size_t capacity = 32);
    Dispatcher(const Dispatcher&) = delete;
    Dispatcher& operator=(const Dispatcher&) = delete;
    DispatchResult submit(const Command& command, std::chrono::milliseconds timeout,
        std::function<bool()> cancelled = {});
    using Completion = std::function<void(DispatchResult)>;
    using DeferredExecutor = std::function<std::optional<DispatchResult>(Command, Completion)>;
    void drain(const std::function<DispatchResult(Command)>& execute);
    void drainDeferred(const DeferredExecutor& execute);
    void drainCaptures(const std::function<DispatchResult(Command)>& execute);
    void shutdown();
    std::size_t pending() const;

private:
    void drainMatching(const DeferredExecutor& execute, bool captures);
    struct Request;
    struct State;
    std::shared_ptr<State> state;
};
} // namespace Ftoy::Mcp
