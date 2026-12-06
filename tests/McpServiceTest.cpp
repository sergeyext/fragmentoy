#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <stb_image.h>

#include "mcp/BufferImage.hpp"
#include "mcp/Service.hpp"
#include "mcp/Dispatcher.hpp"


TEST(McpServiceTest, RequiresNonemptyToken)
{
    mcp::Dispatcher dispatcher;
    EXPECT_THROW(mcp::Service(8765, "", dispatcher), std::invalid_argument);
}

TEST(McpServiceTest, ImmediateShutdownDoesNotHang)
{
    for (int i = 0; i < 20; ++i)
    {
        mcp::Dispatcher dispatcher;
        mcp::Service service(18767, "test-token", dispatcher);
    }
}


TEST(McpServiceTest, ValidatesCaptureArguments)
{
    auto command = mcp::Command(mcp::Command::Type::GetBufferImage);
    std::string error;
    EXPECT_TRUE(mcp::parseBufferImageArguments({{"buffer", "bufferD"}}, command, error));
    EXPECT_EQ(command.target, render::CaptureTarget::BufferD);
    EXPECT_EQ(command.scale, 1.0);
    for (const auto& arguments : std::vector<mcp::protocol::Json> {
             mcp::protocol::Json::object(), {{"buffer", "unknown"}}, {{"buffer", "image"}, {"extra", 1}},
             {{"buffer", "image"}, {"scale", 0}}, {{"buffer", "image"}, {"scale", -1}},
             {{"buffer", "image"}, {"scale", 1.1}}, {{"buffer", "image"}, {"scale", nullptr}},
             {{"buffer", "image"}, {"scale", true}}, {{"buffer", "image"}, {"scale", "0.5"}},
             {{"buffer", "image"}, {"scale", std::numeric_limits<double>::infinity()}}})
    {
        command = mcp::Command(mcp::Command::Type::GetBufferImage);
        EXPECT_FALSE(mcp::parseBufferImageArguments(arguments, command, error)) << arguments;
    }
    EXPECT_TRUE(mcp::parseBufferImageArguments({{"buffer", "image"}, {"scale", 0.25}}, command, error));
    EXPECT_DOUBLE_EQ(command.scale, 0.25);
}

TEST(McpServiceTest, EncodesAsymmetricRgbaAsPng)
{
    const render::CapturedImage image {2, 2, {255, 0, 0, 255, 0, 255, 0, 255,
                                             0, 0, 255, 255, 255, 255, 255, 255}};
    std::string encoded, error;
    ASSERT_TRUE(mcp::encodeBufferImage(image, encoded, error)) << error;
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<unsigned char> bytes;
    unsigned accumulator = 0;
    int bits = 0;
    for (const auto c : encoded)
    {
        if (c == '=') break;
        const auto pos = alphabet.find(c);
        ASSERT_NE(pos, std::string_view::npos);
        accumulator = (accumulator << 6) | static_cast<unsigned>(pos);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            bytes.push_back(static_cast<unsigned char>(accumulator >> bits));
        }
    }
    int width = 0, height = 0, components = 0;
    auto* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &components, 4);
    ASSERT_NE(pixels, nullptr);
    EXPECT_EQ(width, 2);
    EXPECT_EQ(height, 2);
    EXPECT_TRUE(std::equal(image.pixels.begin(), image.pixels.end(), pixels));
    stbi_image_free(pixels);
    EXPECT_FALSE(mcp::encodeBufferImage({2, 2, {}}, encoded, error));
}
