#pragma once

#include <future>
#include <memory>
#include <string>

#include "Mcp/Dispatcher.hpp"
#include "Mcp/Service.hpp"


namespace Ftoy::App
{
// All public operations run on the application thread.
class McpRuntime
{
public:
    enum class Status { Disabled, Enabled, Failed, Stopping };

    McpRuntime(int port, std::string token, bool appImageEnabled);
    ~McpRuntime();
    McpRuntime(const McpRuntime&) = delete;
    McpRuntime& operator=(const McpRuntime&) = delete;

    void start();
    void stop();
    void update();
    void setAppImageEnabled(bool enabled);
    [[nodiscard]] Status getStatus() const;
    [[nodiscard]] const std::string& getError() const;
    [[nodiscard]] Mcp::Dispatcher* getDispatcher() const;

private:
    struct Generation
    {
        Mcp::Dispatcher dispatcher;
        std::unique_ptr<Mcp::Service> service;
    };

    int port;
    std::string token;
    bool appImageEnabled;
    bool requested = false;
    std::string error;
    std::unique_ptr<Generation> generation;
    std::future<void> stopping;
};
} // namespace Ftoy::App
