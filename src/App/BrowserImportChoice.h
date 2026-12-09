#pragma once

#include <cstdint>


namespace Ftoy::App
{
enum class BrowserImportChoice : std::uint8_t
{
    Save = 0,
    Discard = 1,
    Cancel = 2
};
}
