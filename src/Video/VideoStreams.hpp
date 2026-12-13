#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "App/ProjectSession.hpp"
#include "Render/ImageRenderer.hpp"
#include "Video/VideoQueue.hpp"


namespace Ftoy::Video
{
struct VideoPending {};

class VideoStreams
{
public:
    explicit VideoStreams(bool deterministic, const std::function<void()>* initializing = nullptr);

    void beginCompile(const App::ProjectSession& session);
    void prepare(const App::ProjectSession& session, const Project::ProjectChannel& selection,
        Render::ImageChannel& channel, double time);
    void prune(const Render::ImageRenderer& renderer);
    bool update(Render::ImageRenderer& renderer, double target, std::string& error);
    bool restart(Render::ImageRenderer& renderer, std::string& error);
    void clear();
    bool waitUntilReady();

private:
    struct Stream
    {
        Stream(const std::filesystem::path& path, std::uint64_t id, const std::function<void()>* onInitializing);
        const std::function<void()>* initializing;
        VideoQueue queue;
        std::uint64_t id;
        std::vector<std::uint8_t> firstFrame;
        std::uint64_t generation = 0;
        std::uint64_t sequence = 0;
        bool initialized = false, ready = false, authored = false, displayed = false;
    };
    std::map<std::filesystem::path, std::unique_ptr<Stream>> streams;
    std::uint64_t nextId = 1;
    bool deterministic;
    const std::function<void()>* initializing;
};
}
