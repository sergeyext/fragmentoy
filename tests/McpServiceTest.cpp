#include <stdexcept>

#include <gtest/gtest.h>

#include "mcp/Service.hpp"


TEST(McpServiceTest, RequiresNonemptyToken)
{
    EXPECT_THROW(mcp::Service(8765, ""), std::invalid_argument);
}

TEST(McpServiceTest, ImmediateShutdownDoesNotHang)
{
    for (int i = 0; i < 20; ++i)
    {
        mcp::Service service(18767, "test-token");
    }
}
