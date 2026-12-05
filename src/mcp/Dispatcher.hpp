#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace mcp
{
enum class Command { Status };

struct DispatchResult
{
    std::string value;
    std::string error;
};

// The producer waits for a result; only the application thread drains commands.
class Dispatcher
{
public:
    explicit Dispatcher(std::size_t capacity = 32);
    DispatchResult submit(Command command, std::chrono::milliseconds timeout,
        std::function<bool()> cancelled = {});
    void drain(const std::function<std::string(Command)>& execute);
    void shutdown();
    std::size_t pending() const;

private:
    struct Request;
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::shared_ptr<Request>> requests;
    std::size_t capacity;
    bool stopping = false;
};
} // namespace mcp
