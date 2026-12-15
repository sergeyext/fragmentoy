#include <array>
#include <stdexcept>

#include <gtest/gtest.h>

#include "App/CommandLine.hpp"


TEST(CommandLineTest, ParsesSpirvOverrides)
{
    const std::array base { "fragmentoy" };
    const std::array on { "fragmentoy", "--spirv" };
    const std::array off { "fragmentoy", "--no-spirv" };
    const std::array both { "fragmentoy", "--spirv", "--no-spirv" };
    EXPECT_FALSE(Ftoy::App::parseCommandLine(static_cast<int>(base.size()), base.data()).spirvOverride.has_value());
    EXPECT_EQ(Ftoy::App::parseCommandLine(static_cast<int>(on.size()), on.data()).spirvOverride, true);
    EXPECT_EQ(Ftoy::App::parseCommandLine(static_cast<int>(off.size()), off.data()).spirvOverride, false);
    EXPECT_THROW((void)Ftoy::App::parseCommandLine(static_cast<int>(both.size()), both.data()), std::invalid_argument);
}

TEST(CommandLineTest, PreservesExistingOptions)
{
    const std::array args { "fragmentoy", "--mcp", "--mcp-port", "1234", "example.json", "--no-spirv" };
    const auto parsed = Ftoy::App::parseCommandLine(static_cast<int>(args.size()), args.data());
    EXPECT_TRUE(parsed.mcpEnabled);
    EXPECT_EQ(parsed.mcpPort, 1234);
    ASSERT_TRUE(parsed.projectPath.has_value());
    EXPECT_EQ(*parsed.projectPath, "example.json");
    EXPECT_EQ(parsed.spirvOverride, false);
}
