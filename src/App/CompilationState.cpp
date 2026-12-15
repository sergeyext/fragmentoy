#include <optional>
#include <span>

#include "Ui/CompilationProgress.hpp"

#include "CompilationState.hpp"
#include "PreparedShaderModules.hpp"


namespace Ftoy::App
{
bool isCompilationBusy(const CompilationState state)
{
    return state == CompilationState::Pending || state == CompilationState::Running;
}

void CompilationOutput::complete(const bool success, const std::string& diagnostic,
    const std::string& statistics)
{
    text = success ? "Compilation succeeded" : "Compilation failed";
    if (!statistics.empty())
        text += "\n\n" + statistics;
    if (!diagnostic.empty())
        text += "\n\n" + diagnostic;
    if (!success)
        open = true;
}

static std::optional<std::size_t> instructionCount(const std::span<const std::uint32_t> words)
{
    constexpr std::size_t headerWords = 5;
    constexpr std::uint32_t magic = 0x07230203u;
    constexpr unsigned wordCountShift = 16;
    if (words.size() < headerWords || words.front() != magic)
        return std::nullopt;
    std::size_t count = 0;
    for (auto offset = headerWords; offset < words.size();)
    {
        const auto length = words[offset] >> wordCountShift;
        if (length == 0 || length > words.size() - offset)
            return std::nullopt;
        offset += length;
        ++count;
    }
    return count;
}

std::string formatCompilationStatistics(const double processed, const double compiled,
    const Render::ImageProject& project, const Render::ShaderPreparationResult& prepared)
{
    auto result = Ui::formatCompilationDurations(processed, compiled);
    struct Metrics
    {
        std::optional<std::size_t> instructions = 0;
        std::size_t bytes = 0;
    };
    Metrics rawTotal, optimizedTotal;
    constexpr auto rawLabel = "glslang SPIR-V";
    constexpr auto optimizedLabel = "Optimized SPIR-V";
    const auto append = [&](const char* label, const Metrics& metrics)
    {
        if (metrics.bytes == 0)
            return;
        result += "\n  ";
        result += label;
        result += ": " + (metrics.instructions ? std::to_string(*metrics.instructions) : std::string("unknown")) +
            " instructions, " + std::to_string(metrics.bytes) + " bytes";
    };
    const auto appendModule = [&](const char* label, const std::vector<std::uint32_t>& words, Metrics& total)
    {
        if (words.empty())
            return;
        const Metrics metrics {instructionCount(words), words.size() * sizeof(std::uint32_t)};
        append(label, metrics);
        total.bytes += metrics.bytes;
        if (total.instructions && metrics.instructions)
            *total.instructions += *metrics.instructions;
        else
            total.instructions.reset();
    };
    forEachPreparedModule(project, prepared, [&](const std::string& name, const Render::PreparedShader& shader)
    {
        if (&shader == &prepared.vertex || (shader.rawSpirv.empty() && shader.spirv.empty()))
            return;
        result += "\n\n" + name;
        appendModule(rawLabel, shader.rawSpirv, rawTotal);
        appendModule(optimizedLabel, shader.spirv, optimizedTotal);
    });
    if (rawTotal.bytes != 0 || optimizedTotal.bytes != 0)
    {
        result += "\n\nTotal";
        append(rawLabel, rawTotal);
        append(optimizedLabel, optimizedTotal);
    }
    return result;
}
}
