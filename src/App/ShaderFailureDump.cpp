#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Project/ProjectPaths.hpp"

#include "ShaderFailureDump.hpp"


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

void dumpShaderFailure(const std::filesystem::path& projectPath, const Render::ImageProject& project,
    const Render::ShaderPreparationResult& prepared, std::string& diagnostic)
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
            directory = output / ("failure-" + std::to_string(timestamp) + "-" + std::to_string(index));
            if (std::filesystem::create_directory(directory))
                break;
        }
        writeFile(directory / "diagnostics.txt", diagnostic.data(), diagnostic.size());
        writeShader(directory, "Vertex", prepared.vertex);
        std::size_t index = 0;
        const auto writePass = [&](const std::string& name)
        {
            if (index < prepared.shaders.size())
                writeShader(directory, name, prepared.shaders[index++]);
        };
        for (std::size_t i = 0; i < project.buffers.size(); ++i)
            if (project.buffers[i])
                writePass(std::string("Buffer") + static_cast<char>('A' + i));
        writePass("Image");
        if (project.cubeA) writePass("CubeA");
        if (project.sound) writePass("Sound");
        if (project.volumeA) writePass("VolumeA");
        diagnostic += "\nShader intermediates written to " + Project::pathUtf8(directory);
    }
    catch (const std::exception& error)
    {
        diagnostic += "\nCannot write shader intermediates: " + std::string(error.what());
    }
}
}
