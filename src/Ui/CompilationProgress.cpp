#include <cmath>
#include <numbers>

#include "CompilationProgress.hpp"


namespace Ftoy::Ui
{
float compilationPulseAlpha(const double elapsedSeconds)
{
    if (!std::isfinite(elapsedSeconds))
        return 0.25f;
    constexpr auto period = 1.2;
    const auto phase = std::fmod(elapsedSeconds, period) * (2.0 * std::numbers::pi / period);
    return static_cast<float>(0.25 + 0.45 * (0.5 - 0.5 * std::cos(phase)));
}
}
