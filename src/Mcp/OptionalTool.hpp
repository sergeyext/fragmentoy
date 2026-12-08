#pragma once

#include <atomic>
#include <cstdint>


namespace Ftoy::Mcp
{
class OptionalTool
{
public:
    [[nodiscard]] std::uint64_t snapshot() const;
    [[nodiscard]] bool enabled() const;
    [[nodiscard]] bool accepts(std::uint64_t snapshot) const;
    bool setEnabled(bool enabled);

private:
    std::atomic<std::uint64_t> state {0};
};
}
