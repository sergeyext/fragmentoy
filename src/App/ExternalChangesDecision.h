#pragma once

#include <cstdint>


namespace Ftoy::App
{
enum class ExternalChangesDecision : uint8_t
{
    None = 0,
    No = 1,
    Yes = 2,
    AlwaysLoad = 3
};
}
