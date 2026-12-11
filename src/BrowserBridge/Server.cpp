#include <atomic>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <optional>
#include <queue>
#include <regex>
#include <thread>
#include <utility>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "Server.hpp"


namespace Ftoy::BrowserBridge
{
using Json = nlohmann::json;

struct Server::State
{
    explicit State(const int port) : port(port) {}
    int port;
    httplib::Server server;
    std::thread thread;
    mutable std::mutex mutex;
    std::condition_variable changed;
    bool running = false;
    std::atomic<bool> listenerFinished = false;
    bool occupied = false;
    std::string activeId;
    std::uint64_t nextToken = 0;
    std::uint64_t activeToken = 0;
    std::optional<Request> request;
    std::queue<std::string> replies;
};

static bool validOrigin(const std::string& origin)
{
    // Loopback limits remote access; this Origin check rejects ordinary web pages and missing Origins.
    // Firefox assigns each extension installation a UUID, unlike the stable Chromium extension ID
    // relevant to a future port. Other Firefox extensions and local native clients can forge Origin,
    // so this is not authentication. The absence of pairing is deliberate for this local workflow;
    // revisit the trust boundary if the protocol expands.
    static const std::regex pattern(
        R"(^moz-extension://[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$)");
    return std::regex_match(origin, pattern);
}

Server::Server(const int port) : state(std::make_unique<State>(port))
{
    state->server.set_read_timeout(2, 0);
    state->server.set_pre_routing_handler([](const httplib::Request& request, httplib::Response& response)
    {
        if (!validOrigin(request.get_header_value("Origin")))
        {
            response.status = 403;
            std::clog << "Browser Bridge rejected Origin\n";
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });
    state->server.WebSocket("/", [this](const httplib::Request&, httplib::ws::WebSocket& socket)
    {
        std::clog << "Browser Bridge connected\n";
        std::string text;
        if (socket.read(text) != httplib::ws::ReadResult::Text)
            return;
        std::string id;
        try
        {
            const auto json = Json::parse(text);
            if (json.is_object() && json.contains("id") && json.at("id").is_string())
                id = json.at("id").get<std::string>();
            if (!json.is_object() || id.empty() || !json.contains("version") || json.at("version") != 1 ||
                !json.contains("method") || !json.at("method").is_string())
                throw std::runtime_error("Invalid request");
            const auto method = json.at("method").get<std::string>();
            if (method != "export_project" && method != "import_project")
                throw std::runtime_error("Unsupported method");
            if (method == "export_project" && (!json.contains("project") || !json.at("project").is_object()))
                throw std::runtime_error("Missing project");
            {
                std::lock_guard lock(state->mutex);
                if (!state->running || state->occupied)
                    throw std::runtime_error("Bridge is busy");
                state->occupied = true;
                state->activeId = id;
                state->activeToken = ++state->nextToken;
                state->request = Request { state->activeToken, id, method,
                    method == "export_project" ? json.at("project").dump() : "" };
            }
            std::clog << "Browser Bridge request " << method << " " << id << '\n';
            if (!socket.send(Json({{"version", 1}, {"id", id}, {"status", "pending"}}).dump()))
            {
                std::lock_guard lock(state->mutex);
                state->request.reset();
                state->occupied = false;
                return;
            }
            std::unique_lock lock(state->mutex);
            while (state->running)
            {
                state->changed.wait(lock, [this] { return !state->running || !state->replies.empty(); });
                if (!state->running) break;
                auto reply = std::move(state->replies.front());
                state->replies.pop();
                const auto status = Json::parse(reply).at("status").get<std::string>();
                lock.unlock();
                const auto sent = socket.send(reply);
                lock.lock();
                if (!sent)
                    std::cerr << "Browser Bridge: cannot send response\n";
                if (!sent || (status != "pending" && status != "awaiting_user"))
                {
                    std::clog << "Browser Bridge result " << id << ": " << status << '\n';
                    break;
                }
            }
            state->request.reset();
            while (!state->replies.empty()) state->replies.pop();
            state->occupied = false;
            std::clog << "Browser Bridge completed " << id << '\n';
        }
        catch (const std::exception&)
        {
            std::clog << "Browser Bridge rejected invalid request\n";
            if (!id.empty()) socket.send(Json({{"version", 1}, {"id", id}, {"status", "error"},
                {"message", "Invalid or unsupported request"}}).dump());
        }
    });
}

Server::~Server()
{
    stop();
}

bool Server::start()
{
    std::lock_guard lock(state->mutex);
    if (state->running) return true;
    if (!state->server.bind_to_port("127.0.0.1", state->port))
    {
        std::cerr << "Browser Bridge cannot bind 127.0.0.1:" << state->port << '\n';
        return false;
    }
    state->running = true;
    state->listenerFinished = false;
    state->thread = std::thread([this]
    {
        state->server.listen_after_bind();
        state->listenerFinished = true;
    });
    while (!state->server.is_running() && !state->listenerFinished) std::this_thread::yield();
    if (state->listenerFinished)
    {
        state->running = false;
        state->thread.join();
        std::cerr << "Browser Bridge listener failed\n";
        return false;
    }
    std::clog << "Browser Bridge listening on 127.0.0.1:" << state->port << '\n';
    return true;
}

void Server::stop()
{
    {
        std::lock_guard lock(state->mutex);
        if (!state->running) return;
        state->running = false;
        state->changed.notify_all();
    }
    state->server.stop();
    if (state->thread.joinable()) state->thread.join();
    std::clog << "Browser Bridge stopped\n";
}

bool Server::isRunning() const
{
    std::lock_guard lock(state->mutex);
    return state->running;
}

std::optional<Request> Server::takeRequest()
{
    std::lock_guard lock(state->mutex);
    return std::exchange(state->request, std::nullopt);
}

void Server::respond(const std::uint64_t token, const std::string& status, const std::string& message,
    const std::string& project)
{
    std::lock_guard lock(state->mutex);
    if (!state->running || !state->occupied || state->activeToken != token) return;
    Json reply = {{"version", 1}, {"id", state->activeId}, {"status", status}};
    if (!message.empty()) reply["message"] = message;
    if (!project.empty())
    {
        reply["project"] = Json::parse(project);
        if (!reply["project"].is_object())
            throw std::runtime_error("Browser Bridge project must be an object");
    }
    state->replies.emplace(reply.dump());
    state->changed.notify_one();
}
}
