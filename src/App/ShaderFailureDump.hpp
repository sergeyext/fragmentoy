#pragma once

#include <filesystem>
#include <span>
#include <string>

#include "Render/ImageInputs.hpp"
#include "Render/ProgramBinary.hpp"
#include "Render/ShaderPreparationWorker.hpp"


namespace Ftoy::App
{
// Appends the dump location or a filesystem error without replacing the supplied report.
void dumpShaderIntermediates(const std::filesystem::path& projectPath, const Render::ImageProject& project,
    const Render::ShaderPreparationResult& prepared, std::string& report, bool success,
    std::span<const Render::ProgramBinary> binaries = {});
}
