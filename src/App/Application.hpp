#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "App/Playback.hpp"
#include "Render/ImageRenderer.hpp"


namespace Ftoy::App
{
void runApplication(const char* projectPath, bool mcpEnabled, int mcpPort, const std::string& mcpToken);

struct AutomatedRun
{
    std::filesystem::path projectPath;
    int width = 0;
    int height = 0;
    int frames = 0;
    double delta = 1.0 / 60.0;
    std::array<float, 4> date {};
    PreviewInput input {};
    decltype(Render::ImageFrame::keyboard) keyboard {};
    int audioFramesPerFrame = 0;
    int audioUnderrunAtFrame = -1;
    int audioUnderrunFrames = 0;
    std::vector<float>* audioSamples = nullptr;
    int replaceProjectAtFrame = -1;
    std::filesystem::path replacementProjectPath;
};

Render::CapturedImage runAutomated(const AutomatedRun& configuration);
} // namespace Ftoy::App
