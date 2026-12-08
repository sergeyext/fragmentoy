#include <gtest/gtest.h>

#include "Ui/ChannelDrag.hpp"
#include "Ui/ChannelLayout.hpp"


TEST(ChannelLayoutTest, AdaptsCardsAndHeightToHostWidth)
{
    const auto wide = Ftoy::Ui::channelLayout(824.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(wide.cardWidth, 200.0f);
    EXPECT_FLOAT_EQ(wide.cardHeight, 110.0f);
    EXPECT_FLOAT_EQ(wide.panelHeight, 130.0f);
    const auto narrow = Ftoy::Ui::channelLayout(224.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(narrow.cardWidth, 50.0f);
    EXPECT_FLOAT_EQ(narrow.cardHeight, 50.0f);
    EXPECT_FLOAT_EQ(narrow.panelHeight, 70.0f);
    const auto tiny = Ftoy::Ui::channelLayout(0.0f, 8.0f, 4.0f, 16.0f);
    EXPECT_FLOAT_EQ(tiny.cardWidth, 24.0f);
    EXPECT_FLOAT_EQ(tiny.panelHeight, 70.0f);
}

TEST(ChannelDragTest, MovesOnlyOnReleaseOverTarget)
{
    auto drag = Ftoy::Ui::ChannelDrag{};
    EXPECT_FALSE(Ftoy::Ui::advanceChannelDrag(drag, true, true, false, Ftoy::Ui::ChannelDock::Left));
    EXPECT_TRUE(drag.active);
    EXPECT_EQ(Ftoy::Ui::advanceChannelDrag(drag, false, false, false, Ftoy::Ui::ChannelDock::Left), Ftoy::Ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(Ftoy::Ui::advanceChannelDrag(drag, false, false, false, Ftoy::Ui::ChannelDock::Right));
    Ftoy::Ui::advanceChannelDrag(drag, true, true, false, Ftoy::Ui::ChannelDock::Right);
    EXPECT_FALSE(Ftoy::Ui::advanceChannelDrag(drag, false, false, false, std::nullopt));
}

TEST(ChannelDragTest, CancellationPreventsRestartUntilRelease)
{
    auto drag = Ftoy::Ui::ChannelDrag{};
    Ftoy::Ui::advanceChannelDrag(drag, true, true, false, Ftoy::Ui::ChannelDock::Left);
    EXPECT_FALSE(Ftoy::Ui::advanceChannelDrag(drag, false, true, true, Ftoy::Ui::ChannelDock::Left));
    EXPECT_FALSE(drag.active);
    Ftoy::Ui::advanceChannelDrag(drag, true, true, false, Ftoy::Ui::ChannelDock::Left);
    EXPECT_FALSE(drag.active);
    EXPECT_FALSE(Ftoy::Ui::advanceChannelDrag(drag, false, false, false, Ftoy::Ui::ChannelDock::Left));
    Ftoy::Ui::advanceChannelDrag(drag, true, true, false, Ftoy::Ui::ChannelDock::Right);
    EXPECT_EQ(Ftoy::Ui::advanceChannelDrag(drag, false, false, false, Ftoy::Ui::ChannelDock::Right), Ftoy::Ui::ChannelDock::Right);
}
