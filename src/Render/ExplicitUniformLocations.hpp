#pragma once

#include <map>
#include <string>


namespace Ftoy::Render
{
std::string assignUniformLocations(
    const std::string& source,
    const std::map<std::string, std::string>& uniformNames,
    const std::string& internalName);
}
