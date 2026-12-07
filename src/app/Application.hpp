#pragma once

#include <string>


namespace app
{
void runApplication(const char* projectPath, bool mcpEnabled, int mcpPort, const std::string& mcpToken);
} // namespace app
