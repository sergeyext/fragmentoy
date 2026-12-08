#pragma once

namespace Ui
{
struct ChannelLayout
{
    float cardWidth;
    float cardHeight;
    float panelHeight;
};

ChannelLayout channelLayout(float width, float horizontalSpacing, float verticalSpacing, float textHeight);

} // namespace Ui
