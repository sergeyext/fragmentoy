#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace mcp
{
struct Command
{
    enum Type { Status, Open, Save } type;
    std::string path;
    bool discardUnsaved = false;
    Command(Type type) : type(type) {}
};

struct DispatchResult
{
    std::string value;
    std::string error;
    std::string path;
    bool dirty = false;
    DispatchResult() = default;
    DispatchResult(std::string value) : value(std::move(value)) {}
    DispatchResult(std::string value, std::string error) : value(std::move(value)), error(std::move(error)) {}
};

// The producer waits for a result; only the application thread drains commands.
class Dispatcher
{
public:
    explicit Dispatcher(std::size_t capacity = 32);
    DispatchResult submit(Command command, std::chrono::milliseconds timeout,
        std::function<bool()> cancelled = {});
    void drain(const std::function<DispatchResult(Command)>& execute);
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
