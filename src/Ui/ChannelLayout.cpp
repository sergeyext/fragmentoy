#include <algorithm>

#include "ChannelLayout.hpp"


namespace Ftoy::Ui
{
ChannelLayout channelLayout(const float width, const float horizontalSpacing, const float verticalSpacing,
    const float textHeight)
{
    const auto cardWidth = std::max(24.0f, (width - horizontalSpacing * 3.0f) / 4.0f);
    const auto cardHeight = std::clamp(cardWidth * 0.56f, 50.0f, 110.0f);
    return {cardWidth, cardHeight, cardHeight + textHeight + verticalSpacing};
}

} // namespace Ftoy::Ui
