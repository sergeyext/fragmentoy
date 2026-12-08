#pragma once

#include <filesystem>
#include <string>


namespace Ftoy::Git
{

enum class BaselineStatus
{
    Committed,
    NewFile,
    Unavailable,
    Error
};

struct Baseline
{
    BaselineStatus status = BaselineStatus::Unavailable;
    std::string text;
    std::string repository;
    std::string head;
    std::string path;
    std::string error;
};

// Owns one libgit2 initialization reference. Keep alive through every Git operation.
class GitRepository
{
public:
    GitRepository();
    ~GitRepository();
    GitRepository(const GitRepository&) = delete;
    GitRepository& operator=(const GitRepository&) = delete;

    // Reads only HEAD. The index is consulted solely to determine new-file eligibility.
    [[nodiscard]] Baseline readBaseline(const std::filesystem::path& shaderPath, const Baseline* cached = nullptr) const;

private:
    bool initialized = false;
};

}
