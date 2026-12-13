#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "Render/UniformLocations.hpp"

#include "ExplicitUniformLocations.hpp"


namespace Ftoy::Render
{
struct Token
{
    std::string_view text;
    std::size_t begin;
    std::size_t end;
};

static bool identifierStart(const char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

static bool identifierPart(const char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

static std::vector<Token> tokenize(const std::string& source)
{
    std::vector<Token> tokens;
    for (auto i = std::size_t{0}; i < source.size();)
    {
        if (std::isspace(static_cast<unsigned char>(source[i])))
        {
            ++i;
            continue;
        }
        if (source[i] == '#')
        {
            while (i < source.size() && source[i] != '\n')
                ++i;
            continue;
        }
        if (source[i] == '/' && i + 1 < source.size() && source[i + 1] == '/')
        {
            i += 2;
            while (i < source.size() && source[i] != '\n')
                ++i;
            continue;
        }
        if (source[i] == '/' && i + 1 < source.size() && source[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < source.size() && (source[i] != '*' || source[i + 1] != '/'))
                ++i;
            i = std::min(i + 2, source.size());
            continue;
        }
        const auto begin = i++;
        if (identifierStart(source[begin]))
            while (i < source.size() && identifierPart(source[i]))
                ++i;
        tokens.emplace_back(Token{std::string_view(source).substr(begin, i - begin), begin, i});
    }
    return tokens;
}

std::string assignUniformLocations(
    const std::string& source,
    const std::map<std::string, std::string>& uniformNames,
    const std::string& internalName)
{
    const std::map<std::string, int32_t> managed {
        {"iResolution", UniformLocations::Resolution}, {"iTime", UniformLocations::Time},
        {"iTimeDelta", UniformLocations::TimeDelta}, {"iFrameRate", UniformLocations::FrameRate},
        {"iSampleRate", UniformLocations::SampleRate}, {"iFrame", UniformLocations::Frame},
        {"iMouse", UniformLocations::Mouse}, {"iDate", UniformLocations::Date},
        {"iChannelTime", UniformLocations::ChannelTime}, {"iChannelResolution", UniformLocations::ChannelResolution},
        {"iChannel0", UniformLocations::Channel0}, {"iChannel1", UniformLocations::Channel1},
        {"iChannel2", UniformLocations::Channel2}, {"iChannel3", UniformLocations::Channel3},
    };
    std::map<std::string, int32_t> mapped;
    for (const auto& [original, location] : managed)
        if (const auto it = uniformNames.find(original); it != uniformNames.end())
            mapped.emplace(it->second, location);
    if (!internalName.empty())
        if (const auto it = uniformNames.find(internalName); it != uniformNames.end())
            mapped.emplace(it->second, UniformLocations::Internal);

    const auto tokens = tokenize(source);
    std::map<std::size_t, std::string> edits;
    auto depth = 0;
    for (auto i = std::size_t{0}; i < tokens.size(); ++i)
    {
        if (tokens[i].text == "{")
            ++depth;
        else if (tokens[i].text == "}")
            --depth;
        if (depth != 0 || tokens[i].text != "uniform")
            continue;
        auto end = i + 1;
        while (end < tokens.size() && tokens[end].text != ";" && tokens[end].text != "{")
            ++end;
        if (end == tokens.size() || tokens[end].text != ";")
            continue;
        auto first = i + 1;
        while (first < end && tokens[first].text != "," && tokens[first].text != "[")
            ++first;
        if (first <= i + 2)
            continue;
        const auto name = first - 1;
        auto hasManaged = mapped.contains(std::string(tokens[name].text));
        for (auto j = first; j + 1 < end; ++j)
            if (tokens[j].text == "," && mapped.contains(std::string(tokens[j + 1].text)))
                hasManaged = true;
        if (!hasManaged)
        {
            i = end;
            continue;
        }
        std::string prefix;
        for (auto j = i; j < name; ++j)
            prefix += std::string(tokens[j].text) + " ";
        auto addLayout = [&](const std::size_t pos, const std::string_view identifier)
        {
            if (const auto it = mapped.find(std::string(identifier)); it != mapped.end())
                edits[pos] += "layout(location = " + std::to_string(it->second) + ") ";
        };
        addLayout(tokens[i].begin, tokens[name].text);
        for (auto j = first; j < end; ++j)
        {
            if (tokens[j].text != "," || j + 1 >= end)
                continue;
            auto replacement = std::string("; ");
            if (const auto it = mapped.find(std::string(tokens[j + 1].text)); it != mapped.end())
                replacement += "layout(location = " + std::to_string(it->second) + ") ";
            replacement += prefix;
            edits[tokens[j].begin] = replacement;
        }
        i = end;
    }
    std::string result;
    for (auto i = std::size_t{0}; i < source.size(); ++i)
    {
        if (const auto it = edits.find(i); it != edits.end())
        {
            result += it->second;
            if (source[i] == ',')
                continue;
        }
        result += source[i];
    }
    return result;
}
}
