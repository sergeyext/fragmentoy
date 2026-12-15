#pragma once

#include <functional>

#include "Render/SpirvOptimization.hpp"


namespace Ftoy::Ui
{
struct SpirvOptionsMenu
{
    bool supported;
    bool enabled;
    Render::SpirvOptimization optimization;
    bool dontInline;
    bool dontUnroll;
    bool alwaysSaveIntermediates;
    const std::function<void(Render::SpirvOptimization)>& setOptimization;
    const std::function<void(bool)>& setDontInline;
    const std::function<void(bool)>& setDontUnroll;
    const std::function<void(bool)>& setAlwaysSaveIntermediates;
};

void drawSpirvOptionsMenu(const SpirvOptionsMenu& options);
}
