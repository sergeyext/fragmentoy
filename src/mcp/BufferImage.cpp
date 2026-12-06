#include <array>
#include <cassert>
#include <cmath>
#include <vector>

#include <stb_image_write.h>

#include "BufferImage.hpp"


namespace mcp
{
bool parseBufferImageArguments(const protocol::Json& arguments, Command& command, std::string& error)
{
    if (!arguments.is_object() || !arguments.contains("buffer") || !arguments["buffer"].is_string() ||
        arguments.size() > (arguments.contains("scale") ? 2U : 1U))
    {
        error = "Expected buffer and optional scale";
        return false;
    }
    constexpr std::array<const char*, 5> names {"image", "bufferA", "bufferB", "bufferC", "bufferD"};
    const auto name = arguments["buffer"].get<std::string>();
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
    command.target = static_cast<render::CaptureTarget>(index);
    return true;
}

bool encodeBufferImage(const render::CapturedImage& image, std::string& encoded, std::string& error)
{
    encoded.clear();
    // Bound stb's signed arithmetic and the in-memory PNG/base64 response.
    constexpr auto maxBytes = std::size_t{64} * 1024 * 1024;
    if (image.width <= 0 || image.height <= 0 || static_cast<std::size_t>(image.width) > maxBytes / 4 ||
        static_cast<std::size_t>(image.height) > maxBytes / (static_cast<std::size_t>(image.width) * 4) ||
        image.pixels.size() != static_cast<std::size_t>(image.width) * image.height * 4)
    {
        error = "Capture dimensions or pixel data are invalid or too large";
        return false;
    }
    struct Output { std::vector<unsigned char> bytes; bool failed = false; } output;
    const auto append = [](void* context, void* data, const int size)
    {
        assert(context != nullptr);
        auto& out = *static_cast<Output*>(context);
        if (size < 0 || static_cast<std::size_t>(size) > maxBytes - out.bytes.size())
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
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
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
