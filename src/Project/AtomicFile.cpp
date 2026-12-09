#include <algorithm>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstring>
#include <unistd.h>
#endif

#include "AtomicFile.hpp"


namespace Ftoy::Project
{
void writeAtomically(const std::filesystem::path& path, const std::string& bytes)
{
    auto directory = path.parent_path();
    if (directory.empty())
        directory = ".";
#ifdef _WIN32
    std::filesystem::path temporary;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (unsigned attempt = 0; attempt < 1000 && file == INVALID_HANDLE_VALUE; ++attempt)
    {
        temporary = directory / (path.filename().wstring() + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
                                 std::to_wstring(attempt));
        file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            throw std::runtime_error("Cannot create temporary file: Windows error " +
                                     std::to_string(GetLastError()));
    }
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create unique temporary file");
    struct TempFile
    {
        HANDLE file;
        std::filesystem::path path;
        ~TempFile()
        {
            if (file != INVALID_HANDLE_VALUE)
                CloseHandle(file);
            if (!path.empty())
                DeleteFileW(path.c_str());
        }
    } guard { file, temporary };
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const auto count = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 0x7fffffff));
        DWORD written = 0;
        if (!WriteFile(guard.file, bytes.data() + offset, count, &written, nullptr) || written == 0)
            throw std::runtime_error("Cannot write file: Windows error " + std::to_string(GetLastError()));
        offset += written;
    }
    const BOOL closed = CloseHandle(guard.file);
    guard.file = INVALID_HANDLE_VALUE;
    if (!closed)
        throw std::runtime_error("Cannot close file: Windows error " + std::to_string(GetLastError()));
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace file: Windows error " + std::to_string(GetLastError()));
    guard.path.clear();
#else
    auto pattern = (directory / (path.filename().string() + ".tmp.XXXXXX")).string();
    std::vector<char> temporary(pattern.begin(), pattern.end());
    temporary.push_back('\0');
    const int file = mkstemp(temporary.data());
    if (file < 0)
        throw std::runtime_error("Cannot create temporary file: " + std::string(std::strerror(errno)));
    struct TempFile
    {
        int file;
        std::string path;
        ~TempFile()
        {
            if (file >= 0)
                close(file);
            if (!path.empty())
                unlink(path.c_str());
        }
    } guard { file, temporary.data() };
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const auto written = write(guard.file, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            throw std::runtime_error("Cannot write file: " + std::string(std::strerror(errno)));
        offset += static_cast<std::size_t>(written);
    }
    const int closed = close(guard.file);
    guard.file = -1;
    if (closed != 0)
        throw std::runtime_error("Cannot close file: " + std::string(std::strerror(errno)));
    std::error_code error;
    std::filesystem::rename(guard.path, path, error);
    if (error)
        throw std::runtime_error("Cannot replace file: " + error.message());
    guard.path.clear();
#endif
}

}
