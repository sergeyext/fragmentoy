#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Project/ProjectPaths.hpp"

#include "ShaderFailureDump.hpp"
#include "PreparedShaderModules.hpp"


namespace Ftoy::App
{
static void writeFile(const std::filesystem::path& path, const char* data, const std::size_t size)
{
    auto stream = std::ofstream(path, std::ios::binary);
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.write(data, static_cast<std::streamsize>(size));
    stream.close();
}

static void writeShader(const std::filesystem::path& directory, const std::string& name, const Render::PreparedShader& shader)
{
    const auto writeText = [&](const char* suffix, const std::string& value)
    {
        if (!value.empty())
            writeFile(directory / (name + suffix), value.data(), value.size());
    };
    const auto writeBinary = [&](const char* suffix, const std::vector<std::uint32_t>& value)
    {
        if (!value.empty())
            writeFile(directory / (name + suffix), reinterpret_cast<const char*>(value.data()),
                value.size() * sizeof(value.front()));
    };
    writeText(".angle.glsl", shader.angleSource);
    writeText(".glsl", shader.source);
    writeBinary(".raw.spv", shader.rawSpirv);
    writeText(".raw.spvasm", shader.rawDisassembly);
    writeBinary(".optimized.spv", shader.spirv);
    writeText(".optimized.spvasm", shader.optimizedDisassembly);
}

void dumpShaderIntermediates(const std::filesystem::path& projectPath, const Render::ImageProject& project,
    const Render::ShaderPreparationResult& prepared, std::string& report, const bool success,
    const std::span<const Render::ProgramBinary> binaries)
{
    if (projectPath.empty())
        return;
    try
    {
        const auto output = projectPath.parent_path() / "output";
        std::filesystem::create_directories(output);
        const auto timestamp = std::chrono::system_clock::now().time_since_epoch().count();
        std::filesystem::path directory;
        for (std::uint64_t index = 0;; ++index)
        {
            directory = output / ((success ? "success-" : "failure-") + std::to_string(timestamp) + "-" + std::to_string(index));
            if (std::filesystem::create_directory(directory))
                break;
        }
        const auto contents = success && report.empty() ? std::string("Compilation succeeded") : report;
        writeFile(directory / "diagnostics.txt", contents.data(), contents.size());
        std::size_t index = 0;
        forEachPreparedModule(project, prepared, [&](const std::string& name, const Render::PreparedShader& shader)
        {
            writeShader(directory, name, shader);
            if (&shader == &prepared.vertex)
                return;
            const auto binaryIndex = index++;
            if (binaryIndex >= binaries.size() || binaries[binaryIndex].bytes.empty())
                return;
            const auto& binary = binaries[binaryIndex];
            writeFile(directory / (name + ".internal.bin"),
                reinterpret_cast<const char*>(binary.bytes.data()), binary.bytes.size());
            const auto format = std::to_string(binary.format) + "\n";
            writeFile(directory / (name + ".internal.format.txt"), format.data(), format.size());
        });
        report += "\nShader intermediates written to " + Project::pathUtf8(directory);
    }
    catch (const std::exception& error)
    {
        report += "\nCannot write shader intermediates: " + std::string(error.what());
    }
}
}
