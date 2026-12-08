#pragma once

#include <string>

#include "Render/ImageRenderer.hpp"


namespace Platform
{
bool captureFramebuffer(int width, int height, Render::CapturedImage& result, std::string& error);
}
