#pragma once

#include <string>

#include <imgui.h>

#include "App/CompilationState.hpp"


namespace Ftoy::Ui
{
struct CompilationConsoleLayout
{
    float statusHeight;
    float bodyHeight;
    float splitterHeight;
    float splitHeight;
    float minimumPaneHeight;
    float outputHeight;
    float contentHeight;
    bool showOutput;
    bool fullscreen;
};

[[nodiscard]] CompilationConsoleLayout compilationConsoleLayout(
    ImVec2 available, float frameHeight, float spacing, float fraction, bool open, bool fullscreen);
void drawCompilationConsole(const CompilationConsoleLayout& layout, ImVec2 origin, float width,
    float& fraction, std::string& text, ImFont* font);
void drawCompilationOutputButton(App::CompilationOutput& output);
void drawCompilationErrorButton(const char* label, App::CompilationOutput& output);
}
