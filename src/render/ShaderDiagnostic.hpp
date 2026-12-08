#pragma once

#include <cstddef>
#include <string>
#include <vector>


namespace render
{
enum class ShaderSource
{
    Image,
    BufferA,
    BufferB,
    BufferC,
    BufferD,
    Common,
    CubeA,
    Sound
};

struct ShaderDiagnostic
{
    ShaderSource source;
    std::size_t line;
    std::string message;
    std::size_t column = 0;
};

void appendShaderDiagnostics(
    const std::string& log,
    ShaderSource passSource,
    const std::string& common,
    const std::string& pass,
    std::vector<ShaderDiagnostic>& diagnostics);
} // namespace render
