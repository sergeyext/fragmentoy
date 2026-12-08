#pragma once

#include <optional>


namespace Ftoy::Ui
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

} // namespace Ftoy::Ui
