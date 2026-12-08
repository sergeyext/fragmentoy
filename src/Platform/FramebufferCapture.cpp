#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

#include <GL/glew.h>

#include "FramebufferCapture.hpp"


namespace Ftoy::Platform
{
bool captureFramebuffer(const int width, const int height, Render::CapturedImage& result, std::string& error)
{
    constexpr auto maxSize = std::numeric_limits<std::size_t>::max();
    if (width <= 0 || height <= 0 || static_cast<std::size_t>(width) > maxSize / 4 ||
        static_cast<std::size_t>(height) > maxSize / (static_cast<std::size_t>(width) * 4))
    {
        error = "Framebuffer dimensions are invalid or too large";
        return false;
    }
    const auto rowSize = static_cast<std::size_t>(width) * 4;
    std::vector<unsigned char> pixels;
    try
    {
        pixels.resize(rowSize * static_cast<std::size_t>(height));
    }
    catch (const std::exception&)
    {
        error = "Cannot allocate framebuffer capture pixels";
        return false;
    }

    struct State
    {
        GLint framebuffer = 0, readBuffer = 0, packBuffer = 0;
        GLint alignment = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
        State()
        {
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &framebuffer);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            glGetIntegerv(GL_READ_BUFFER, &readBuffer);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
            glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
            glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
            glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
            glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
        }
        ~State()
        {
            glReadBuffer(static_cast<GLenum>(readBuffer));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
            glPixelStorei(GL_PACK_ALIGNMENT, alignment);
            glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
            glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
            glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
        }
    } state;
    while (glGetError() != GL_NO_ERROR) {}
    glReadBuffer(GL_BACK);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (glGetError() != GL_NO_ERROR)
    {
        error = "OpenGL framebuffer readback failed";
        return false;
    }
    for (int y = 0; y < height / 2; ++y)
    {
        const auto top = pixels.begin() + static_cast<std::size_t>(y) * rowSize;
        const auto bottom = pixels.begin() + static_cast<std::size_t>(height - 1 - y) * rowSize;
        std::swap_ranges(top, top + rowSize, bottom);
    }
    for (std::size_t i = 3; i < pixels.size(); i += 4)
        pixels[i] = 255;
    result = {width, height, std::move(pixels)};
    return true;
}
} // namespace Ftoy::Platform
