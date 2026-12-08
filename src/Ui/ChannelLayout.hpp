#pragma once

namespace Ftoy::Ui
{
struct ChannelLayout
{
    float cardWidth;
    float cardHeight;
    float panelHeight;
};

ChannelLayout channelLayout(float width, float horizontalSpacing, float verticalSpacing, float textHeight);

} // namespace Ftoy::Ui
