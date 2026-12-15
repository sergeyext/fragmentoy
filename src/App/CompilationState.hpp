#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>


namespace Ftoy::Render
{
struct ImageProject;
struct ShaderPreparationResult;
}

namespace Ftoy::App
{
enum class CompilationState : std::uint8_t
{
    Pending = 0,
    Running = 1,
    Succeeded = 2,
    Failed = 3,
    Superseded = 4
};

[[nodiscard]] bool isCompilationBusy(CompilationState state);

struct CompilationOutput
{
    bool open = false;
    std::string text;

    void complete(bool success, const std::string& diagnostic, const std::string& statistics = {});
};

[[nodiscard]] std::string formatCompilationStatistics(double processed, double compiled,
    const Render::ImageProject& project, const Render::ShaderPreparationResult& prepared,
    std::span<const std::size_t> internalBinarySizes = {});
}
