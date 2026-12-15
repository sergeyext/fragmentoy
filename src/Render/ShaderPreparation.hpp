#pragma once

#include <array>
#include <cstdint>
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
    int vertexUniformComponents = 0;
    int vertexTextureImageUnits = 0;
    int vertexAttribs = 0;
    int varyingFloats = 0;
    int fragmentInputComponents = 0;
    int vertexOutputComponents = 0;
    int minProgramTexelOffset = 0;
    int maxProgramTexelOffset = 0;
    int fragmentImageUniforms = 0;
    int fragmentAtomicCounters = 0;
    int samples = 0;
};

struct ShaderPreparationInput
{
    std::string common;
    std::string source;
    std::array<std::string, 4> samplers;
    ShaderSource passSource = ShaderSource::Image;
    ShaderLimits limits;
    bool spirv = false;
};

struct OfflineUniform
{
    std::string name;
    int location = -1;
    int type = 0;
    int size = 0;
    int blockIndex = -1;
};

struct PreparedShader
{
    std::string source;
    std::vector<std::uint32_t> spirv;
    std::vector<OfflineUniform> uniforms;
    std::map<std::string, std::string> uniformNames;
    std::string internalName;
    std::string error;
    std::string errorStage;
    std::vector<ShaderDiagnostic> diagnostics;
};

PreparedShader prepareShader(const ShaderPreparationInput& input);
PreparedShader prepareVertexSpirv(const ShaderLimits& limits);
}
