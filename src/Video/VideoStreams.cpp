#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

#include "Assets/ChannelAssets.hpp"

#include "VideoStreams.hpp"


namespace Ftoy::Video
{
VideoStreams::VideoStreams(const bool deterministic, const std::function<void()>* initializing)
    : deterministic(deterministic), initializing(initializing)
{
}

void VideoStreams::beginCompile(const App::ProjectSession& session)
{
    for (auto& [path, stream] : streams) stream->authored = false;
    const auto& project = session.getProject();
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
    {
        const auto* pass = project.getPass(static_cast<Project::SourceId>(i));
        if (pass == nullptr) continue;
        for (const auto& channel : pass->channels)
        {
            if (channel.source != Project::ChannelSource::Video) continue;
            try
            {
                const auto asset = Assets::resolveChannelAsset(channel, session.getCatalog(), session.getPath());
                const auto found = streams.find(asset.path);
                if (found != streams.end()) found->second->authored = true;
            }
            catch (const std::exception&)
            {
                // Preparation reports invalid bindings; keep scanning other authored sources.
            }
        }
    }
}

void VideoStreams::prepare(const App::ProjectSession& session, const Project::ProjectChannel& selection,
    Render::ImageChannel& channel, const double time)
{
    const auto asset = Assets::resolveChannelAsset(selection, session.getCatalog(), session.getPath());
    auto found = streams.find(asset.path);
    if (found == streams.end())
        found = streams.emplace(asset.path, std::make_unique<Stream>(asset.path, nextId++, initializing)).first;
    auto& stream = found->second;
    stream->authored = true;
    if (!stream->initialized)
    {
        if (deterministic && !stream->queue.waitUntilInitialized())
            throw std::runtime_error(stream->queue.error());
        if (!stream->queue.initialized())
        {
            if (const auto error = stream->queue.error(); !error.empty()) throw std::runtime_error(error);
            throw VideoPending {};
        }
        stream->firstFrame.resize(static_cast<std::size_t>(stream->queue.width()) *
            static_cast<std::size_t>(stream->queue.height()) * 4);
        stream->initialized = true;
    }
    if (!stream->ready)
    {
        if (deterministic && !stream->queue.waitUntilFull())
            throw std::runtime_error(stream->queue.error());
        VideoQueue::Frame frame;
        if (!stream->queue.acquireFirst(frame))
        {
            if (const auto error = stream->queue.error(); !error.empty()) throw std::runtime_error(error);
            throw VideoPending {};
        }
        std::copy(frame.pixels.begin(), frame.pixels.end(), stream->firstFrame.begin());
        stream->queue.release(frame);
        stream->ready = true;
        if (time > 0) stream->queue.reset(time);
    }
    channel.videoId = stream->id;
    channel.videoFlipY = selection.flipY;
    channel.width = stream->queue.width();
    channel.height = stream->queue.height();
    channel.videoFirstFrame = stream->firstFrame;
}

void VideoStreams::prune(const Render::ImageRenderer& renderer)
{
    std::erase_if(streams, [&](const auto& item)
    {
        return !item.second->authored && !renderer.hasVideo(item.second->id);
    });
}

bool VideoStreams::update(Render::ImageRenderer& renderer, const double target, std::string& error)
{
    for (auto& [path, stream] : streams)
    {
        if (!stream->ready || !renderer.hasVideo(stream->id)) continue;
        if (deterministic && !stream->queue.waitForTarget(target))
        {
            error = stream->queue.error();
            continue;
        }
        VideoQueue::Frame frame;
        if (stream->queue.acquire(target, frame))
        {
            const bool changed = !stream->displayed || frame.generation != stream->generation ||
                frame.sequence != stream->sequence;
            const bool uploaded = !changed || renderer.uploadVideoFrame(stream->id, frame.pixels, frame.pts, error);
            if (uploaded && changed)
            {
                stream->displayed = true;
                stream->generation = frame.generation;
                stream->sequence = frame.sequence;
            }
            stream->queue.release(frame);
            if (!uploaded) return false;
        }
        else if (const auto failure = stream->queue.error(); !failure.empty())
        {
            error = failure;
        }
    }
    return true;
}

bool VideoStreams::restart(Render::ImageRenderer& renderer, std::string& error)
{
    bool visible = false;
    std::string failure;
    for (auto& [path, stream] : streams)
    {
        stream->queue.reset();
        stream->displayed = false;
        if (stream->ready && renderer.hasVideo(stream->id))
        {
            std::string uploadError;
            if (renderer.uploadVideoFrame(stream->id, stream->firstFrame, 0, uploadError)) visible = true;
            else if (failure.empty()) failure = std::move(uploadError);
        }
    }
    if (!failure.empty()) error = std::move(failure);
    return visible;
}

void VideoStreams::clear()
{
    streams.clear();
}

bool VideoStreams::waitUntilReady()
{
    for (const auto& [path, stream] : streams)
        if (!stream->queue.waitUntilFull()) return false;
    return true;
}

VideoStreams::Stream::Stream(const std::filesystem::path& path, const std::uint64_t id,
    const std::function<void()>* onInitializing)
    : initializing(onInitializing), queue(path, {nullptr, this, nullptr,
        onInitializing == nullptr ? nullptr : +[](void* context)
        {
            const auto* stream = static_cast<const Stream*>(context);
            (*stream->initializing)();
        }}), id(id)
{
}
}
