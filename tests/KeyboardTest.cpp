#include <gtest/gtest.h>

#include "Platform/Keyboard.hpp"

TEST(Keyboard, PressRepeatReleaseAndFocusLoss)
{
    Ftoy::Platform::Keyboard keyboard;
    keyboard.key(GLFW_KEY_A, GLFW_PRESS);
    EXPECT_EQ(keyboard.snapshot()[65], 255);
    EXPECT_EQ(keyboard.snapshot()[256 + 65], 255);
    EXPECT_EQ(keyboard.snapshot()[512 + 65], 255);
    keyboard.clearPressed();
    keyboard.key(GLFW_KEY_A, GLFW_REPEAT);
    EXPECT_EQ(keyboard.snapshot()[256 + 65], 0);
    EXPECT_EQ(keyboard.snapshot()[512 + 65], 255);
    keyboard.key(GLFW_KEY_A, GLFW_RELEASE);
    EXPECT_EQ(keyboard.snapshot()[65], 0);
    keyboard.key(GLFW_KEY_A, GLFW_PRESS);
    EXPECT_EQ(keyboard.snapshot()[512 + 65], 0);
    keyboard.clearHeld();
    EXPECT_EQ(keyboard.snapshot()[65], 0);
    EXPECT_EQ(keyboard.snapshot()[256 + 65], 255);
}

TEST(Keyboard, ModifierRemainsHeldUntilBothKeysRelease)
{
    Ftoy::Platform::Keyboard keyboard;
    keyboard.key(GLFW_KEY_LEFT_SHIFT, GLFW_PRESS);
    keyboard.key(GLFW_KEY_RIGHT_SHIFT, GLFW_PRESS);
    keyboard.key(GLFW_KEY_LEFT_SHIFT, GLFW_RELEASE);
    EXPECT_EQ(keyboard.snapshot()[16], 255);
    keyboard.key(GLFW_KEY_RIGHT_SHIFT, GLFW_RELEASE);
    EXPECT_EQ(keyboard.snapshot()[16], 0);
}
