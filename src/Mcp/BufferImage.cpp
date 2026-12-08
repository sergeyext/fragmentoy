#include <array>
#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

#include <stb_image_write.h>

#include "BufferImage.hpp"


namespace Ftoy::Mcp
{
bool parseBufferImageArguments(const mcp::protocol::Json& arguments, Command& command, std::string& error)
{
    if (!arguments.is_object() || !arguments.contains("buffer") || !arguments["buffer"].is_string() ||
        arguments.size() > (arguments.contains("scale") ? 2U : 1U))
    {
        error = "Expected buffer and optional scale";
        return false;
    }
    constexpr std::array<const char*, 5> names {"image", "bufferA", "bufferB", "bufferC", "bufferD"};
    const auto name = arguments["buffer"].get<std::string>();
    if (name == "cubeA")
    {
        error = "Cube A image capture is not supported";
        return false;
    }
    if (name == "volumeA")
    {
        error = "Volume A image capture is not supported";
        return false;
    }
    auto index = std::size_t{0};
    while (index < names.size() && name != names[index])
        ++index;
    if (index == names.size())
    {
        error = "Unknown buffer";
        return false;
    }
    if (arguments.contains("scale"))
    {
        if (!arguments["scale"].is_number())
        {
            error = "Scale must be a finite number in (0, 1]";
            return false;
        }
        command.scale = arguments["scale"].get<double>();
        if (!std::isfinite(command.scale) || command.scale <= 0 || command.scale > 1)
        {
            error = "Scale must be a finite number in (0, 1]";
            return false;
        }
    }
    command.target = static_cast<Render::CaptureTarget>(index);
    return true;
}

bool encodeBufferImage(const Render::CapturedImage& image, std::string& encoded, std::string& error)
{
    encoded.clear();
    // stb uses signed int for the filtered PNG data, its growable compressor buffer,
    // and the per-row filter score. Leave headroom for worst-case compressed data.
    constexpr auto intMax = static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (image.width <= 0 || image.height <= 0 || static_cast<std::size_t>(image.width) > intMax / (4 * 128))
    {
        error = "Capture dimensions or pixel data are invalid or too large";
        return false;
    }
    const auto rowBytes = static_cast<std::size_t>(image.width) * 4;
    if (static_cast<std::size_t>(image.height) > (intMax / 4) / (rowBytes + 1) ||
        image.pixels.size() != rowBytes * static_cast<std::size_t>(image.height))
    {
        error = "Capture dimensions or pixel data are invalid or too large";
        return false;
    }
    struct Output { std::vector<unsigned char> bytes; bool failed = false; } output;
    const auto append = [](void* context, void* data, const int size)
    {
        assert(context != nullptr);
        auto& out = *static_cast<Output*>(context);
        if (size < 0 || static_cast<std::size_t>(size) > out.bytes.max_size() - out.bytes.size())
        {
            out.failed = true;
            return;
        }
        try
        {
            assert(data != nullptr);
            const auto* begin = static_cast<const unsigned char*>(data);
            out.bytes.insert(out.bytes.end(), begin, begin + size);
        }
        catch (...) { out.failed = true; }
    };
    if (!stbi_write_png_to_func(append, &output, image.width, image.height, 4, image.pixels.data(), image.width * 4) ||
        output.failed || output.bytes.empty())
    {
        error = "Cannot encode capture as PNG";
        return false;
    }
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (output.bytes.size() > (encoded.max_size() / 4) * 3 ||
        output.bytes.size() > std::numeric_limits<std::size_t>::max() - 2)
    {
        error = "Encoded capture is too large";
        return false;
    }
    encoded.reserve(((output.bytes.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < output.bytes.size(); i += 3)
    {
        const auto remaining = output.bytes.size() - i;
        const auto bits = (static_cast<unsigned>(output.bytes[i]) << 16) |
            (remaining > 1 ? static_cast<unsigned>(output.bytes[i + 1]) << 8 : 0) |
            (remaining > 2 ? static_cast<unsigned>(output.bytes[i + 2]) : 0);
        encoded += alphabet[(bits >> 18) & 63];
        encoded += alphabet[(bits >> 12) & 63];
        encoded += remaining > 1 ? alphabet[(bits >> 6) & 63] : '=';
        encoded += remaining > 2 ? alphabet[bits & 63] : '=';
    }
    return true;
}
}
