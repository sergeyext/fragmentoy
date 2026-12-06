#pragma once

#include <string>

#include "render/ImageRenderer.hpp"


namespace platform
{
bool captureFramebuffer(int width, int height, render::CapturedImage& result, std::string& error);
}
