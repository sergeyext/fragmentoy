#pragma once

#include <memory>
#include <string>
#include <thread>

#include <cxxmcp/server/http_transport.hpp>
#include <cxxmcp/server/server.hpp>


namespace mcp
{
class Dispatcher;
class Service
{
public:
    Service(int port, const std::string& token, Dispatcher& dispatcher);
    ~Service();
    void stop();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

private:
    Dispatcher& dispatcher;
    std::unique_ptr<server::Server> server;
    server::HttpTransport* transport = nullptr; // Owned by server and valid until its destruction.
    std::thread worker;
};
} // namespace mcp
