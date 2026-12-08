#pragma once

#include <filesystem>
#include <string>


namespace Project
{
void writeAtomically(const std::filesystem::path& path, const std::string& bytes);
}
