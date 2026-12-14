#include <algorithm>
#include <exception>
#include <utility>

#include "Dispatcher.hpp"

namespace Ftoy::Mcp
{
struct Dispatcher::Request
{
    Command command = Command(Command::Type::Status);
    std::chrono::steady_clock::time_point deadline;
    std::function<bool()> cancelled;
    DispatchResult result;
    bool running = false;
    bool done = false;
};

struct Dispatcher::State
{
    explicit State(const std::size_t queueCapacity) : capacity(queueCapacity) {}
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::shared_ptr<Request>> requests;
    std::vector<std::shared_ptr<Request>> running;
    std::size_t capacity;
    bool stopping = false;
};

Dispatcher::Dispatcher(const std::size_t capacity) : state(std::make_shared<State>(capacity)) {}

DispatchResult Dispatcher::submit(const Command& command, const std::chrono::milliseconds timeout,
    std::function<bool()> cancelled)
{
    const auto shared = state;
    const auto request = std::make_shared<Request>();
    request->command = command;
    request->deadline = std::chrono::steady_clock::now() + timeout;
    request->cancelled = std::move(cancelled);
    std::unique_lock lock(shared->mutex);
    if (shared->stopping)
        return {{}, "Application is shutting down"};
    if (shared->requests.size() >= shared->capacity)
        return {{}, "Request queue is full"};
    shared->requests.push_back(request);
    while (!request->done)
    {
        const auto now = std::chrono::steady_clock::now();
        const bool isCancelled = request->cancelled && request->cancelled();
        if (isCancelled || now >= request->deadline)
        {
            if (request->running)
                std::erase(shared->running, request);
            else
                std::erase(shared->requests, request);
            return {{}, request->running ? "Request started; outcome is unknown" :
                (isCancelled ? "Request cancelled" : "Request expired")};
        }
        shared->changed.wait_until(lock, std::min(request->deadline, now + std::chrono::milliseconds(10)));
    }
    return std::move(request->result);
}

void Dispatcher::drain(const std::function<DispatchResult(Command)>& execute)
{
    drainMatching([&](Command command, Completion) -> std::optional<DispatchResult>
    {
        return execute(command);
    }, false);
}

void Dispatcher::drainDeferred(const DeferredExecutor& execute)
{
    drainMatching(execute, false);
}

void Dispatcher::drainCaptures(const std::function<DispatchResult(Command)>& execute)
{
    drainMatching([&](Command command, Completion) -> std::optional<DispatchResult> { return execute(command); }, true);
}

void Dispatcher::drainMatching(const DeferredExecutor& execute, const bool captures)
{
    const auto shared = state;
    const auto limit = pending();
    for (std::size_t i = 0; i < limit; ++i)
    {
        std::shared_ptr<Request> request;
        {
            std::lock_guard lock(shared->mutex);
            if (shared->requests.empty() || shared->stopping)
                return;
            const auto match = std::ranges::find_if(shared->requests, [captures](const auto& item)
            {
                return (item->command.type == Command::Type::GetAppImage) == captures;
            });
            if (match == shared->requests.end())
                return;
            request = *match;
            shared->requests.erase(match);
            if (std::chrono::steady_clock::now() >= request->deadline ||
                (request->cancelled && request->cancelled()))
            {
                request->result.error = "Request cancelled or expired";
                request->done = true;
                shared->changed.notify_all();
                continue;
            }
            request->running = true;
            shared->running.emplace_back(request);
        }
        const Completion complete = [weakState = std::weak_ptr(shared), weakRequest = std::weak_ptr(request)](
            DispatchResult result)
        {
            const auto lockedState = weakState.lock();
            const auto lockedRequest = weakRequest.lock();
            if (!lockedState || !lockedRequest)
                return;
            const auto lock = std::lock_guard(lockedState->mutex);
            if (lockedRequest->done ||
                std::ranges::find(lockedState->running, lockedRequest) == lockedState->running.end())
                return;
            lockedRequest->result = std::move(result);
            lockedRequest->done = true;
            std::erase(lockedState->running, lockedRequest);
            lockedState->changed.notify_all();
        };
        try
        {
            auto result = execute(request->command, complete);
            if (result)
                complete(std::move(*result));
        }
        catch (const std::exception& error) { complete(DispatchResult {{}, error.what()}); }
        catch (...) { complete(DispatchResult {{}, "Unknown application error"}); }
    }
}

void Dispatcher::shutdown()
{
    const auto shared = state;
    const auto lock = std::lock_guard(shared->mutex);
    shared->stopping = true;
    for (const auto& request : shared->requests)
    {
        request->result.error = "Application is shutting down";
        request->done = true;
    }
    for (const auto& request : shared->running)
    {
        request->result.error = "Application is shutting down";
        request->done = true;
    }
    shared->requests.clear();
    shared->running.clear();
    shared->changed.notify_all();
}

std::size_t Dispatcher::pending() const
{
    const auto lock = std::lock_guard(state->mutex);
    return state->requests.size();
}
} // namespace Ftoy::Mcp
