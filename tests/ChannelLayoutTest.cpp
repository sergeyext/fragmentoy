#include <gtest/gtest.h>

#include "Ui/ChannelDrag.hpp"
#include "Ui/ChannelLayout.hpp"


TEST(ChannelLayoutTest, AdaptsCardsAndHeightToHostWidth)
{
    const auto wide = Ui::channelLayout(824.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(wide.cardWidth, 200.0f);
    EXPECT_FLOAT_EQ(wide.cardHeight, 110.0f);
    EXPECT_FLOAT_EQ(wide.panelHeight, 130.0f);
    const auto narrow = Ui::channelLayout(224.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(narrow.cardWidth, 50.0f);
    EXPECT_FLOAT_EQ(narrow.cardHeight, 50.0f);
    EXPECT_FLOAT_EQ(narrow.panelHeight, 70.0f);
    const auto tiny = Ui::channelLayout(0.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(tiny.cardWidth, 24.0f);
    EXPECT_FLOAT_EQ(tiny.panelHeight, 70.0f);
}

TEST(ChannelDragTest, MovesOnlyOnReleaseOverTarget)
{
    auto drag = Ui::ChannelDrag{};
    EXPECT_FALSE(Ui::advanceChannelDrag(drag, true, true, false, Ui::ChannelDock::Left));
    EXPECT_TRUE(drag.active);
    EXPECT_EQ(Ui::advanceChannelDrag(drag, false, false, false, Ui::ChannelDock::Left), Ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(Ui::advanceChannelDrag(drag, false, false, false, Ui::ChannelDock::Right));
    Ui::advanceChannelDrag(drag, true, true, false, Ui::ChannelDock::Right);
    EXPECT_FALSE(Ui::advanceChannelDrag(drag, false, false, false, std::nullopt));
}

TEST(ChannelDragTest, CancellationPreventsRestartUntilRelease)
{
    auto drag = Ui::ChannelDrag{};
    Ui::advanceChannelDrag(drag, true, true, false, Ui::ChannelDock::Left);
    EXPECT_FALSE(Ui::advanceChannelDrag(drag, false, true, true, Ui::ChannelDock::Left));
    EXPECT_FALSE(drag.active);
    Ui::advanceChannelDrag(drag, true, true, false, Ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(Ui::advanceChannelDrag(drag, false, false, false, Ui::ChannelDock::Left));
    Ui::advanceChannelDrag(drag, true, true, false, Ui::ChannelDock::Right);
    EXPECT_EQ(Ui::advanceChannelDrag(drag, false, false, false, Ui::ChannelDock::Right), Ui::ChannelDock::Right);
}
