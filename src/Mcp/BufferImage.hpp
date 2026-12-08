#pragma once

#include <string>

#include <cxxmcp/protocol/tool.hpp>

#include "Mcp/Dispatcher.hpp"


namespace Ftoy::Mcp
{
bool parseBufferImageArguments(const mcp::protocol::Json& arguments, Command& command, std::string& error);
bool encodeBufferImage(const Render::CapturedImage& image, std::string& encoded, std::string& error);
}
