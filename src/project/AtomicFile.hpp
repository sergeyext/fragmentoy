#pragma once

#include <filesystem>
#include <string>


namespace project
{
void writeAtomically(const std::filesystem::path& path, const std::string& bytes);
}
