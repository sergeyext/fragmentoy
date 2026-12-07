#pragma once

namespace ui
{
struct ChannelLayout
{
    float cardWidth;
    float cardHeight;
    float panelHeight;
};

ChannelLayout channelLayout(float width, float horizontalSpacing, float verticalSpacing, float textHeight);

} // namespace ui
