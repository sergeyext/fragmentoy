#include <chrono>
#include <exception>
#include <iostream>
#include <utility>

#include "McpRuntime.hpp"


namespace Ftoy::App
{
McpRuntime::McpRuntime(const int port, std::string token, const bool appImageEnabled) :
    port(port), token(std::move(token)), appImageEnabled(appImageEnabled)
{
}

McpRuntime::~McpRuntime()
{
    stop();
    if (stopping.valid())
        stopping.wait();
}

void McpRuntime::start()
{
    if (requested && getStatus() != Status::Failed)
        return;
    if (generation)
        stop();
    requested = true;
    error.clear();
    update();
}

void McpRuntime::stop()
{
    requested = false;
    error.clear();
    if (!generation)
        return;
    generation->dispatcher.shutdown();
    // HTTP clients can hold a connection open until the SDK timeout; do not join on the UI thread.
    stopping = std::async(std::launch::async, [old = std::move(generation)]() mutable { old.reset(); });
}

void McpRuntime::update()
{
    if (stopping.valid())
    {
        if (stopping.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        stopping.get();
    }
    if (!requested || generation || !error.empty())
        return;
    try
    {
        auto next = std::make_unique<Generation>();
        next->service = std::make_unique<Mcp::Service>(port, token, next->dispatcher,
            Mcp::Service::AppImageHandler{}, appImageEnabled);
        generation = std::move(next);
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        std::cerr << "Cannot start MCP server: " << error << '\n';
    }
}

void McpRuntime::setAppImageEnabled(const bool enabled)
{
    appImageEnabled = enabled;
    if (generation)
        generation->service->setAppImageEnabled(enabled);
}

McpRuntime::Status McpRuntime::getStatus() const
{
    if (stopping.valid())
        return Status::Stopping;
    if (!requested)
        return Status::Disabled;
    if (!error.empty() || (generation && generation->service->hasStartupFailed()))
        return Status::Failed;
    return Status::Enabled;
}

const std::string& McpRuntime::getError() const
{
    return error;
}

Mcp::Dispatcher* McpRuntime::getDispatcher() const
{
    return generation ? &generation->dispatcher : nullptr;
}
} // namespace Ftoy::App
