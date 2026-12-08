#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include <GLFW/glfw3.h>

#include "Render/ImageInputs.hpp"

namespace Ftoy::Platform
{
class Keyboard
{
public:
    void key(const int key, const int action)
    {
        if (key < 0 || key > GLFW_KEY_LAST || action == GLFW_REPEAT)
            return;
        int code = 0;
        if ((key >= GLFW_KEY_A && key <= GLFW_KEY_Z) || (key >= GLFW_KEY_0 && key <= GLFW_KEY_9))
            code = key;
        else if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12)
            code = 112 + key - GLFW_KEY_F1;
        else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)
            code = 96 + key - GLFW_KEY_KP_0;
        else
        {
            switch (key)
            {
            case GLFW_KEY_CAPS_LOCK: code = 20; break;
            case GLFW_KEY_NUM_LOCK: code = 144; break;
            case GLFW_KEY_SCROLL_LOCK: code = 145; break;
            case GLFW_KEY_KP_MULTIPLY: code = 106; break;
            case GLFW_KEY_KP_ADD: code = 107; break;
            case GLFW_KEY_KP_SUBTRACT: code = 109; break;
            case GLFW_KEY_KP_DECIMAL: code = 110; break;
            case GLFW_KEY_KP_DIVIDE: code = 111; break;
            case GLFW_KEY_KP_ENTER: code = 13; break;
            case GLFW_KEY_SPACE: code = 32; break;
            case GLFW_KEY_ESCAPE: code = 27; break;
            case GLFW_KEY_ENTER: code = 13; break;
            case GLFW_KEY_TAB: code = 9; break;
            case GLFW_KEY_BACKSPACE: code = 8; break;
            case GLFW_KEY_INSERT: code = 45; break;
            case GLFW_KEY_DELETE: code = 46; break;
            case GLFW_KEY_RIGHT: code = 39; break;
            case GLFW_KEY_LEFT: code = 37; break;
            case GLFW_KEY_DOWN: code = 40; break;
            case GLFW_KEY_UP: code = 38; break;
            case GLFW_KEY_PAGE_UP: code = 33; break;
            case GLFW_KEY_PAGE_DOWN: code = 34; break;
            case GLFW_KEY_HOME: code = 36; break;
            case GLFW_KEY_END: code = 35; break;
            case GLFW_KEY_LEFT_SHIFT: case GLFW_KEY_RIGHT_SHIFT: code = 16; break;
            case GLFW_KEY_LEFT_CONTROL: case GLFW_KEY_RIGHT_CONTROL: code = 17; break;
            case GLFW_KEY_LEFT_ALT: case GLFW_KEY_RIGHT_ALT: code = 18; break;
            case GLFW_KEY_SEMICOLON: code = 186; break;
            case GLFW_KEY_EQUAL: code = 187; break;
            case GLFW_KEY_COMMA: code = 188; break;
            case GLFW_KEY_MINUS: code = 189; break;
            case GLFW_KEY_PERIOD: code = 190; break;
            case GLFW_KEY_SLASH: code = 191; break;
            case GLFW_KEY_GRAVE_ACCENT: code = 192; break;
            case GLFW_KEY_LEFT_BRACKET: code = 219; break;
            case GLFW_KEY_BACKSLASH: code = 220; break;
            case GLFW_KEY_RIGHT_BRACKET: code = 221; break;
            case GLFW_KEY_APOSTROPHE: code = 222; break;
            default: return;
            }
        }
        if (action == GLFW_PRESS && !physical[key])
        {
            physical[key] = true;
            if (counts[code]++ != 0)
                return;

            keys[code] = 255;
            keys[Render::KeyboardWidth + code] = 255;
            keys[2 * Render::KeyboardWidth + code] ^= 255;
        }
        else if (action == GLFW_RELEASE && physical[key])
        {
            physical[key] = false;
            if (--counts[code] == 0)
                keys[code] = 0;
        }
    }

    void clearHeld()
    {
        std::fill_n(keys.begin(), Render::KeyboardWidth, 0);
        physical.fill(false);
        counts.fill(0);
    }
    void clearPressed() { std::fill_n(keys.begin() + Render::KeyboardWidth, Render::KeyboardWidth, 0); }
    [[nodiscard]] const std::array<std::uint8_t, Render::KeyboardWidth * Render::KeyboardRows>& snapshot() const { return keys; }

private:
    std::array<std::uint8_t, Render::KeyboardWidth * Render::KeyboardRows> keys {};
    std::array<bool, GLFW_KEY_LAST + 1> physical {};
    std::array<int, Render::KeyboardWidth> counts {};
};
}
