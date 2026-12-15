#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Render/ShaderPreparation.hpp"


namespace Ftoy::Render
{
struct ShaderPreparationResult
{
    std::uint64_t generation = 0;
    double duration = 0.0;
    std::vector<PreparedShader> shaders;
    std::vector<std::uint32_t> vertexSpirv;
    std::string error;
};

class ShaderPreparationWorker
{
public:
    using Prepare = std::function<PreparedShader(const ShaderPreparationInput&)>;

    explicit ShaderPreparationWorker(Prepare prepare = prepareShader);
    ~ShaderPreparationWorker();
    ShaderPreparationWorker(const ShaderPreparationWorker&) = delete;
    ShaderPreparationWorker& operator=(const ShaderPreparationWorker&) = delete;

    std::uint64_t submit(std::vector<ShaderPreparationInput> inputs);
    void invalidate();
    std::optional<ShaderPreparationResult> poll();
    std::optional<ShaderPreparationResult> wait(std::uint64_t generation);
    std::optional<ShaderPreparationResult> waitFor(std::uint64_t generation, std::chrono::milliseconds timeout);

private:
    struct Request
    {
        std::uint64_t generation;
        std::vector<ShaderPreparationInput> inputs;
    };

    void run(std::stop_token stop);

    Prepare prepare;
    std::mutex mutex;
    std::condition_variable_any changed;
    std::uint64_t latest = 0;
    std::optional<Request> pending;
    std::optional<ShaderPreparationResult> completed;
    std::jthread thread;
};
}
