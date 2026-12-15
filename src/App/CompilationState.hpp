#pragma once

#include <cstdint>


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
}
