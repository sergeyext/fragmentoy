#pragma once

#include <filesystem>
#include <string>

#include "Render/ImageInputs.hpp"
#include "Render/ShaderPreparationWorker.hpp"


namespace Ftoy::App
{
// Appends the dump location or a filesystem error without replacing the compilation diagnostic.
void dumpShaderFailure(const std::filesystem::path& projectPath, const Render::ImageProject& project,
    const Render::ShaderPreparationResult& prepared, std::string& diagnostic);
}
