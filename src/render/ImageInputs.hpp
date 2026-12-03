#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>


namespace render
{

struct ImageChannel
{
    enum class Filter
    {
        Nearest,
        Linear,
        Mipmap
    };
    Filter filter = Filter::Linear;
    bool repeat = true;
    bool cube = false;
    int buffer = -1;
    int width = 0, height = 0;
    std::array<std::vector<unsigned char>, 6> pixels;
};

struct ImagePass
{
    std::string source;
    std::array<ImageChannel, 4> channels{};
};

struct ImageProject
{
    std::string common;
    std::array<std::optional<ImagePass>, 4> buffers{};
    ImagePass image;
};

struct ImageFrame
{
    float time = 0, delta = 1.0f / 60.0f, rate = 60;
    int frame = 0;
    std::array<float, 4> mouse{}, date{};
};

} // namespace render
