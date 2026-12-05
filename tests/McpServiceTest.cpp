#include <stdexcept>

#include <gtest/gtest.h>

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
