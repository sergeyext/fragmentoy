#pragma once

#include <optional>

#include "render/ImageInputs.hpp"


namespace app
{
struct PreviewInput
{
    int width;
    int height;
    float mouseX;
    float mouseY;
    bool clicked;
    bool mouseDown;
};

class Playback
{
public:
    explicit Playback(double now);

    void resetForProject(double now);
    void restart(double now);
    void togglePause(double now);
    void finishDrag();
    void advanceFrame();
    void setKeyboard(const decltype(render::ImageFrame::keyboard)& keyboard);

    [[nodiscard]] const render::ImageFrame& prepareFrame(PreviewInput input, double now,
        const std::optional<std::array<float, 4>>& fixedDate = std::nullopt);
    [[nodiscard]] const render::ImageFrame& getFrame() const;
    [[nodiscard]] const bool& getPaused() const;

private:
    render::ImageFrame frame;
    render::ImageFrame renderedFrame;
    bool haveRenderedFrame = false;
    double previous;
    bool dragging = false;
    bool paused = false;
};
} // namespace app
