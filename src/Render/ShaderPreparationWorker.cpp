#include <exception>
#include <utility>

#include "Render/FullscreenVertexShader.hpp"

#include "ShaderPreparationWorker.hpp"


namespace Ftoy::Render
{
ShaderPreparationWorker::ShaderPreparationWorker(Prepare prepareFunction)
    : prepare(std::move(prepareFunction)), thread([this](const std::stop_token stop) { run(stop); })
{
}

ShaderPreparationWorker::~ShaderPreparationWorker()
{
    thread.request_stop();
    changed.notify_all();
    thread.join();
}

std::uint64_t ShaderPreparationWorker::submit(std::vector<ShaderPreparationInput> inputs)
{
    const auto lock = std::lock_guard(mutex);
    const auto generation = ++latest;
    pending = Request { generation, std::move(inputs) };
    completed.reset();
    changed.notify_all();
    return generation;
}

void ShaderPreparationWorker::invalidate()
{
    const auto lock = std::lock_guard(mutex);
    ++latest;
    pending.reset();
    completed.reset();
    changed.notify_all();
}

std::optional<ShaderPreparationResult> ShaderPreparationWorker::poll()
{
    const auto lock = std::lock_guard(mutex);
    return std::exchange(completed, std::nullopt);
}

std::optional<ShaderPreparationResult> ShaderPreparationWorker::wait(const std::uint64_t generation)
{
    auto lock = std::unique_lock(mutex);
    changed.wait(lock, [&] { return generation != latest || completed.has_value(); });
    if (generation != latest)
        return std::nullopt;
    return std::exchange(completed, std::nullopt);
}

std::optional<ShaderPreparationResult> ShaderPreparationWorker::waitFor(
    const std::uint64_t generation, const std::chrono::milliseconds timeout)
{
    auto lock = std::unique_lock(mutex);
    if (!changed.wait_for(lock, timeout, [&] { return generation != latest || completed.has_value(); }) ||
        generation != latest)
        return std::nullopt;
    return std::exchange(completed, std::nullopt);
}

void ShaderPreparationWorker::run(const std::stop_token stop)
{
    while (!stop.stop_requested())
    {
        auto lock = std::unique_lock(mutex);
        if (!changed.wait(lock, stop, [&] { return pending.has_value(); }))
            return;
        auto request = std::move(*pending);
        pending.reset();
        lock.unlock();

        ShaderPreparationResult result;
        result.generation = request.generation;
        const auto started = std::chrono::steady_clock::now();
        try
        {
            if (!request.inputs.empty() && request.inputs.front().spirv)
            {
                result.vertex = prepareVertexSpirv(request.inputs.front().limits,
                    request.inputs.front().spirvOptimization, request.inputs.front().spirvDontInline,
                    request.inputs.front().spirvDontUnroll);
                if (!result.vertex.error.empty())
                    result.error = "Vertex shader (" + result.vertex.errorStage + "): " + result.vertex.error;
            }
            else if (!request.inputs.empty())
                result.vertex.source = fullscreenVertexShader;
            for (const auto& input : request.inputs)
                result.shaders.emplace_back(prepare(input));
        }
        catch (const std::exception& error)
        {
            result.error = error.what();
        }
        catch (...)
        {
            result.error = "Unknown shader preparation error";
        }
        result.duration = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        lock.lock();
        if (request.generation == latest && !stop.stop_requested())
            completed = std::move(result);
        changed.notify_all();
    }
}
}
