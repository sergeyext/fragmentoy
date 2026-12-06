#pragma once

#include <string>

#include <cxxmcp/protocol/tool.hpp>

#include "mcp/Dispatcher.hpp"


namespace mcp
{
bool parseBufferImageArguments(const protocol::Json& arguments, Command& command, std::string& error);
bool encodeBufferImage(const render::CapturedImage& image, std::string& encoded, std::string& error);
}
