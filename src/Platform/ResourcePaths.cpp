#include <cerrno>
#include <filesystem>
#include <stdexcept>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "ResourcePaths.hpp"


namespace Ftoy::Platform
{
std::filesystem::path getResourcesPath()
{
#ifdef _WIN32
    auto buffer = std::vector<wchar_t>(512);
    for (;;)
    {
        const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                "Cannot determine executable path");
        if (length < buffer.size())
            return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path() / "resources";
        if (buffer.size() >= 32768)
            throw std::runtime_error("Executable path exceeds the Windows path limit");
        buffer.resize(buffer.size() * 2);
    }
#else
    auto buffer = std::vector<char>(512);
    for (;;)
    {
        const auto length = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (length < 0)
            throw std::system_error(errno, std::generic_category(), "Cannot read /proc/self/exe");
        if (static_cast<std::size_t>(length) < buffer.size())
            return std::filesystem::path(std::string(buffer.data(), static_cast<std::size_t>(length))).parent_path() /
                "resources";
        buffer.resize(buffer.size() * 2);
    }
#endif
}
}
