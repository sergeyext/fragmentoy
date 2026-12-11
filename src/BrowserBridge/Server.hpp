#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>


namespace Ftoy::BrowserBridge
{
struct Request
{
    std::uint64_t token;
    std::string id;
    std::string method;
    std::string project;
};

class Server
{
public:
    explicit Server(int port = 18765);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    [[nodiscard]] bool start();
    void stop();
    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] std::optional<Request> takeRequest();
    void respond(std::uint64_t token, const std::string& status, const std::string& message = {},
        const std::string& project = {});

private:
    struct State;
    std::unique_ptr<State> state;
};
}
