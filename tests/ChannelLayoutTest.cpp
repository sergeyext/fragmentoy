#include <gtest/gtest.h>

#include "ui/ChannelLayout.hpp"


TEST(ChannelLayoutTest, AdaptsCardsAndHeightToHostWidth)
{
    const auto wide = ui::channelLayout(824.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(wide.cardWidth, 200.0f);
    EXPECT_FLOAT_EQ(wide.cardHeight, 110.0f);
    EXPECT_FLOAT_EQ(wide.panelHeight, 130.0f);
    const auto narrow = ui::channelLayout(224.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(narrow.cardWidth, 50.0f);
    EXPECT_FLOAT_EQ(narrow.cardHeight, 50.0f);
    EXPECT_FLOAT_EQ(narrow.panelHeight, 70.0f);
    const auto tiny = ui::channelLayout(0.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(tiny.cardWidth, 24.0f);
    EXPECT_FLOAT_EQ(tiny.panelHeight, 70.0f);
}
