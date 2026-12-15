#pragma once

#include <cstdint>
#include <string>


namespace Ftoy::App
{
enum class CompilationState : std::uint8_t
{
    Pending = 0,
    Running = 1,
    Succeeded = 2,
    Failed = 3,
    Superseded = 4
};

[[nodiscard]] bool isCompilationBusy(CompilationState state);

struct CompilationOutput
{
    bool open = false;
    std::string text;

    void complete(bool success, const std::string& diagnostic);
};
}
