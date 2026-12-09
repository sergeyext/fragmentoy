#pragma once

#include <cstdint>


namespace Ftoy::App
{
enum class BrowserImportResult : std::uint8_t
{
    Success = 0,
    Cancelled = 1,
    Error = 2
};
}
