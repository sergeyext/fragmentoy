#include "OptionalTool.hpp"


namespace Ftoy::Mcp
{
std::uint64_t OptionalTool::snapshot() const
{
    return state.load();
}

bool OptionalTool::enabled() const
{
    return (snapshot() & 1U) != 0;
}

bool OptionalTool::accepts(const std::uint64_t accepted) const
{
    return (accepted & 1U) != 0 && snapshot() == accepted;
}

bool OptionalTool::setEnabled(const bool enabled)
{
    auto current = state.load();
    for (;;)
    {
        if (((current & 1U) != 0) == enabled)
            return false;
        if (state.compare_exchange_weak(current, current + 1))
            return true;
    }
}
}
