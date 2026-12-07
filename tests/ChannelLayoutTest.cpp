#include <gtest/gtest.h>

#include "ui/ChannelDrag.hpp"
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

TEST(ChannelDragTest, MovesOnlyOnReleaseOverTarget)
{
    auto drag = ui::ChannelDrag{};
    EXPECT_FALSE(ui::advanceChannelDrag(drag, true, true, false, ui::ChannelDock::Left));
    EXPECT_TRUE(drag.active);
    EXPECT_EQ(ui::advanceChannelDrag(drag, false, false, false, ui::ChannelDock::Left), ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(ui::advanceChannelDrag(drag, false, false, false, ui::ChannelDock::Right));
    ui::advanceChannelDrag(drag, true, true, false, ui::ChannelDock::Right);
    EXPECT_FALSE(ui::advanceChannelDrag(drag, false, false, false, std::nullopt));
}

TEST(ChannelDragTest, CancellationPreventsRestartUntilRelease)
{
    auto drag = ui::ChannelDrag{};
    ui::advanceChannelDrag(drag, true, true, false, ui::ChannelDock::Left);
    EXPECT_FALSE(ui::advanceChannelDrag(drag, false, true, true, ui::ChannelDock::Left));
    EXPECT_FALSE(drag.active);
    ui::advanceChannelDrag(drag, true, true, false, ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(ui::advanceChannelDrag(drag, false, false, false, ui::ChannelDock::Left));
    ui::advanceChannelDrag(drag, true, true, false, ui::ChannelDock::Right);
    EXPECT_EQ(ui::advanceChannelDrag(drag, false, false, false, ui::ChannelDock::Right), ui::ChannelDock::Right);
}
