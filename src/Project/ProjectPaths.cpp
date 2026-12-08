#include <filesystem>
#include <stdexcept>
#include <string>

#include "ProjectPaths.hpp"


namespace Ftoy::Project
{
std::filesystem::path utf8Path(const std::string& value)
{
    const auto* first = reinterpret_cast<const char8_t*>(value.data());
    return std::filesystem::path(std::u8string(first, first + value.size()));
}

std::string pathUtf8(const std::filesystem::path& path)
{
    const auto bytes = path.generic_u8string();
    return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
}

void rebasePaths(Project& project, const std::filesystem::path& oldPath, const std::filesystem::path& newPath)
{
    const auto rebase = [&](ProjectPass& pass)
    {
        for (auto& channel : pass.channels)
        {
            if (channel.assetPath.empty())
                continue;
            if (oldPath.empty())
                throw std::runtime_error("Relative asset has no project directory");
            const auto absolute = std::filesystem::absolute(oldPath.parent_path() / utf8Path(channel.assetPath));
            const auto relative = std::filesystem::relative(absolute, std::filesystem::absolute(newPath.parent_path()));
            if (relative.empty())
                throw std::runtime_error("Cannot express asset path relative to the new project location");
            channel.assetPath = pathUtf8(relative);
        }
    };
    rebase(project.image);
    for (auto& pass : project.buffers)
        if (pass)
            rebase(*pass);
    if (project.cubeA)
        rebase(*project.cubeA);
    if (project.volumeA)
        rebase(*project.volumeA);
    if (project.sound)
        rebase(*project.sound);
}

} // namespace Ftoy::Project
