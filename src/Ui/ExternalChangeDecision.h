#pragma once

#include <cstdint>


namespace Ftoy::Ui
{
enum class ExternalChangeDecision : uint8_t
{
    No = 0,
    Yes = 1,
    AlwaysLoad = 2
};
}
