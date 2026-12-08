#include <gtest/gtest.h>

#include "App/Playback.hpp"

TEST(PlaybackInput, MousePressDragReleaseAndFocusLoss)
{
    Ftoy::App::Playback playback(0);
    auto frame = playback.prepareFrame({100, 80, 20, 30, true, true}, 0);
    EXPECT_FLOAT_EQ(frame.mouse[0], 20);
    EXPECT_FLOAT_EQ(frame.mouse[1], 30);
    EXPECT_FLOAT_EQ(frame.mouse[2], 20);
    EXPECT_FLOAT_EQ(frame.mouse[3], 30);
    frame = playback.prepareFrame({100, 80, 120, -5, false, true}, 1);
    EXPECT_FLOAT_EQ(frame.mouse[0], 100);
    EXPECT_FLOAT_EQ(frame.mouse[1], 0);
    EXPECT_FLOAT_EQ(frame.mouse[2], 20);
    EXPECT_FLOAT_EQ(frame.mouse[3], -30);
    playback.finishDrag();
    frame = playback.prepareFrame({100, 80, 50, 50, false, false}, 2);
    EXPECT_FLOAT_EQ(frame.mouse[0], 100);
    EXPECT_FLOAT_EQ(frame.mouse[2], -20);
    EXPECT_FLOAT_EQ(frame.mouse[3], -30);
}
