#include <algorithm>
#include <exception>
#include <utility>

#include "Dispatcher.hpp"

namespace mcp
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

Dispatcher::Dispatcher(const std::size_t capacity) : capacity(capacity) {}

DispatchResult Dispatcher::submit(const Command& command, const std::chrono::milliseconds timeout,
    std::function<bool()> cancelled)
{
    const auto request = std::make_shared<Request>();
    request->command = command;
    request->deadline = std::chrono::steady_clock::now() + timeout;
    request->cancelled = std::move(cancelled);
    std::unique_lock lock(mutex);
    if (stopping)
        return {{}, "Application is shutting down"};
    if (requests.size() >= capacity)
        return {{}, "Request queue is full"};
    requests.push_back(request);
    while (!request->done)
    {
        const auto now = std::chrono::steady_clock::now();
        const bool isCancelled = request->cancelled && request->cancelled();
        if (isCancelled || now >= request->deadline)
        {
            if (!request->running)
                std::erase(requests, request);
            return {{}, request->running ? "Request started; outcome is unknown" :
                (isCancelled ? "Request cancelled" : "Request expired")};
        }
        changed.wait_until(lock, std::min(request->deadline, now + std::chrono::milliseconds(10)));
    }
    return std::move(request->result);
}

void Dispatcher::drain(const std::function<DispatchResult(Command)>& execute)
{
    drainMatching(execute, false);
}

void Dispatcher::drainCaptures(const std::function<DispatchResult(Command)>& execute)
{
    drainMatching(execute, true);
}

void Dispatcher::drainMatching(const std::function<DispatchResult(Command)>& execute, const bool captures)
{
    // Bound work per frame even if producers keep adding requests while draining.
    const auto limit = pending();
    for (std::size_t i = 0; i < limit; ++i)
    {
        std::shared_ptr<Request> request;
        {
            std::lock_guard lock(mutex);
            if (requests.empty() || stopping)
                return;
            const auto match = std::find_if(requests.begin(), requests.end(), [captures](const auto& item)
            {
                return (item->command.type == Command::Type::GetAppImage) == captures;
            });
            if (match == requests.end())
                return;
            request = *match;
            requests.erase(match);
            if (std::chrono::steady_clock::now() >= request->deadline ||
                (request->cancelled && request->cancelled()))
            {
                request->result.error = "Request cancelled or expired";
                request->done = true;
                changed.notify_all();
                continue;
            }
            request->running = true;
        }
        DispatchResult result;
        try { result = execute(request->command); }
        catch (const std::exception& error) { result.error = error.what(); }
        catch (...) { result.error = "Unknown application error"; }
        {
            std::lock_guard lock(mutex);
            request->result = std::move(result);
            request->done = true;
        }
        changed.notify_all();
    }
}

void Dispatcher::shutdown()
{
    std::lock_guard lock(mutex);
    stopping = true;
    for (const auto& request : requests)
    {
        request->result.error = "Application is shutting down";
        request->done = true;
    }
    requests.clear();
    changed.notify_all();
}

std::size_t Dispatcher::pending() const
{
    std::lock_guard lock(mutex);
    return requests.size();
}
} // namespace mcp
