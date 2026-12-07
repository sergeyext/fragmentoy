#pragma once

#include <future>
#include <memory>
#include <string>

#include "mcp/Dispatcher.hpp"
#include "mcp/Service.hpp"


namespace app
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
    [[nodiscard]] mcp::Dispatcher* getDispatcher() const;

private:
    struct Generation
    {
        mcp::Dispatcher dispatcher;
        std::unique_ptr<mcp::Service> service;
    };

    int port;
    std::string token;
    bool appImageEnabled;
    bool requested = false;
    std::string error;
    std::unique_ptr<Generation> generation;
    std::future<void> stopping;
};
} // namespace app
