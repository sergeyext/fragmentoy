#pragma once

#include <cstddef>
#include <string>


namespace render
{
enum class ShaderSource
{
    Image,
    BufferA,
    BufferB,
    BufferC,
    BufferD,
    Common
};

struct ShaderDiagnostic
{
    ShaderSource source;
    std::size_t line;
    std::string message;
    std::size_t column = 0;
};
} // namespace render
