#pragma once

#include <optional>


namespace ui
{
enum class ChannelDock
{
    Left,
    Right
};

struct ChannelDrag
{
    bool active = false;
    bool blockedUntilRelease = false;
};

std::optional<ChannelDock> advanceChannelDrag(
    ChannelDrag& drag, bool started, bool mouseDown, bool cancel, std::optional<ChannelDock> target);

} // namespace ui
