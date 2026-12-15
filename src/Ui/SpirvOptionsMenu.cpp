#include <imgui.h>

#include "SpirvOptionsMenu.hpp"


namespace Ftoy::Ui
{
void drawSpirvOptionsMenu(const SpirvOptionsMenu& options)
{
    if (!ImGui::BeginMenu("SPIR-V Options", options.supported && options.enabled))
        return;
    using Render::SpirvOptimization;
    if (ImGui::MenuItem("Optimize conservative", nullptr, options.optimization == SpirvOptimization::Conservative))
        options.setOptimization(SpirvOptimization::Conservative);
    if (ImGui::MenuItem("Optimize performance", nullptr, options.optimization == SpirvOptimization::Performance))
        options.setOptimization(SpirvOptimization::Performance);
    if (ImGui::MenuItem("Optimize size", nullptr, options.optimization == SpirvOptimization::Size))
        options.setOptimization(SpirvOptimization::Size);
    ImGui::Separator();
    if (ImGui::MenuItem("Don't inline", nullptr, options.dontInline))
        options.setDontInline(!options.dontInline);
    if (ImGui::MenuItem("Don't unroll", nullptr, options.dontUnroll))
        options.setDontUnroll(!options.dontUnroll);
    ImGui::Separator();
    if (ImGui::MenuItem("Always save intermediates", nullptr, options.alwaysSaveIntermediates))
        options.setAlwaysSaveIntermediates(!options.alwaysSaveIntermediates);
    ImGui::EndMenu();
}
}
