#pragma once

#include <array>
#include <map>
#include <string>
#include <vector>

#include "Render/ShaderDiagnostic.hpp"


namespace Ftoy::Render
{
struct ShaderLimits
{
    int fragmentUniformComponents = 0;
    int textureImageUnits = 0;
    int combinedTextureImageUnits = 0;
    int drawBuffers = 0;
};

struct ShaderPreparationInput
{
    std::string common;
    std::string source;
    std::array<std::string, 4> samplers;
    ShaderSource passSource = ShaderSource::Image;
    ShaderLimits limits;
};

struct PreparedShader
{
    std::string source;
    std::map<std::string, std::string> uniformNames;
    std::string internalName;
    std::string error;
    std::vector<ShaderDiagnostic> diagnostics;
};

PreparedShader prepareShader(const ShaderPreparationInput& input);
}
