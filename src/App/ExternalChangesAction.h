#pragma once

#include <cstdint>


namespace Ftoy::App
{
enum class ExternalChangesAction : uint8_t
{
    None = 0,
    Confirm = 1,
    Apply = 2,
    Acknowledge = 3
};
}
