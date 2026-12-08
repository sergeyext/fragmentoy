#include "ChannelDrag.hpp"


namespace Ftoy::Ui
{
std::optional<ChannelDock> advanceChannelDrag(
    ChannelDrag& drag, const bool started, const bool mouseDown, const bool cancel,
    const std::optional<ChannelDock> target)
{
    if (cancel)
    {
        drag.active = false;
        drag.blockedUntilRelease = mouseDown;
        return std::nullopt;
    }
    if (!mouseDown)
    {
        const auto result = drag.active ? target : std::nullopt;
        drag.active = false;
        drag.blockedUntilRelease = false;
        return result;
    }
    if (started && !drag.blockedUntilRelease)
        drag.active = true;
    return std::nullopt;
}

} // namespace Ftoy::Ui
