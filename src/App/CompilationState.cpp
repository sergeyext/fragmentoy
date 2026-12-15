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
    forEachPreparedModule(project, prepared, [&](const std::string& name, const Render::PreparedShader& shader)
    {
        if (shader.rawSpirv.empty() && shader.spirv.empty())
            return;
        result += "\n\n" + name;
        const auto append = [&](const char* label, const std::vector<std::uint32_t>& words)
        {
            if (words.empty())
                return;
            const auto count = instructionCount(words);
            result += "\n  ";
            result += label;
            result += ": " + (count ? std::to_string(*count) : std::string("unknown")) +
                " instructions, " + std::to_string(words.size() * sizeof(std::uint32_t)) + " bytes";
        };
        append("glslang", shader.rawSpirv);
        append("Optimized SPIR-V", shader.spirv);
    });
    return result;
}
}
