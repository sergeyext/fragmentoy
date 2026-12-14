#pragma once

#include <filesystem>
#include <optional>
#include <string>


namespace Ftoy::Project
{
struct FileRevision
{
    std::filesystem::path path;
    std::optional<std::string> contents;
    [[nodiscard]] bool operator==(const FileRevision&) const = default;
};
}
