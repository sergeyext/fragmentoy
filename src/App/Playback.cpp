#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

#include "Playback.hpp"


namespace Ftoy::App
{
Playback::Playback(const double now)
    : previous(now)
{
}

void Playback::resetForProject(const double now)
{
    restart(now);
    paused = false;
}

void Playback::restart(const double now)
{
    frame = {};
    haveRenderedFrame = false;
    dragging = false;
    previous = now;
}

void Playback::togglePause(const double now)
{
    paused = !paused;
    previous = now;
}

void Playback::finishDrag()
{
    dragging = false;
    frame.mouse[2] = -std::abs(frame.mouse[2]);
    frame.mouse[3] = -std::abs(frame.mouse[3]);
}

void Playback::setKeyboard(const decltype(Render::ImageFrame::keyboard)& keyboard)
{
    frame.keyboard = keyboard;
}

void Playback::advanceFrame()
{
    renderedFrame = frame;
    haveRenderedFrame = true;
    ++frame.frame;
}

const Render::ImageFrame& Playback::prepareFrame(const PreviewInput input, const double now,
    const std::optional<std::array<float, 4>>& fixedDate)
{
    if (input.width <= 0 || input.height <= 0)
    {
        previous = now;
        return frame;
    }

    dragging = input.clicked || (dragging && input.mouseDown);
    if (dragging)
    {
        frame.mouse[0] = std::clamp(input.mouseX, 0.0f, static_cast<float>(input.width));
        frame.mouse[1] = std::clamp(input.mouseY, 0.0f, static_cast<float>(input.height));
    }
    if (input.clicked)
    {
        frame.mouse[2] = frame.mouse[0];
        frame.mouse[3] = frame.mouse[1];
    }
    else
    {
        frame.mouse[3] = -std::abs(frame.mouse[3]);
        if (!dragging)
            frame.mouse[2] = -std::abs(frame.mouse[2]);
    }

    if (!paused && frame.frame != 0)
    {
        frame.delta = static_cast<float>(now - previous);
        frame.time += frame.delta;
        frame.rate = frame.delta > 0 ? 1 / frame.delta : 0;
    }
    previous = now;

    if (fixedDate)
    {
        frame.date = *fixedDate;
        return paused && haveRenderedFrame ? renderedFrame : frame;
    }
    const auto wallTime = std::chrono::system_clock::now();
    const auto seconds = std::chrono::floor<std::chrono::seconds>(wallTime);
    const auto stamp = std::chrono::system_clock::to_time_t(seconds);
    if (const auto* local = std::localtime(&stamp); local != nullptr)
    {
        frame.date = {
            static_cast<float>(local->tm_year + 1900),
            static_cast<float>(local->tm_mon + 1),
            static_cast<float>(local->tm_mday),
            local->tm_hour * 3600.0f + local->tm_min * 60.0f + local->tm_sec +
                std::chrono::duration<float>(wallTime - seconds).count()
        };
    }
    return paused && haveRenderedFrame ? renderedFrame : frame;
}

const Render::ImageFrame& Playback::getFrame() const
{
    return frame;
}

const bool& Playback::getPaused() const
{
    return paused;
}
} // namespace Ftoy::App
