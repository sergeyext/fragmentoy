#pragma once

#include <optional>

#include "Render/ImageInputs.hpp"


namespace Ftoy::App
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
    void setKeyboard(const decltype(Render::ImageFrame::keyboard)& keyboard);

    [[nodiscard]] const Render::ImageFrame& prepareFrame(PreviewInput input, double now,
        const std::optional<std::array<float, 4>>& fixedDate = std::nullopt);
    [[nodiscard]] const Render::ImageFrame& getFrame() const;
    [[nodiscard]] const bool& getPaused() const;

private:
    Render::ImageFrame frame;
    Render::ImageFrame renderedFrame;
    bool haveRenderedFrame = false;
    double previous;
    bool dragging = false;
    bool paused = false;
};
} // namespace Ftoy::App
