#pragma once

#include <string>


namespace Ftoy::Ui
{
[[nodiscard]] std::string formatCompilationDurations(double processed, double compiled);
[[nodiscard]] float compilationPulseAlpha(double elapsedSeconds);
}
