#include <algorithm>
#include <array>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include "Render/ExplicitUniformLocations.hpp"
#include "Render/UniformLocations.hpp"


using namespace Ftoy::Render;

TEST(ExplicitUniformLocations, MatchesReflectedNamesAndOnlyDeclarations)
{
    const std::map<std::string, std::string> names {
        {"iTime", "webgl_a"}, {"iResolution", "webgl_b"}, {"iFrame", "missing"},
    };
    const std::string source = "// uniform float webgl_a;\nuniform float webgl_a;\n"
        "uniform vec3 webgl_b;\nuniform float webgl_a_extra;\nvoid main(){ float x = webgl_a; }\n";
    const auto result = assignUniformLocations(source, names, "");
    EXPECT_EQ(result, "// uniform float webgl_a;\nlayout(location = 1) uniform float webgl_a;\n"
        "layout(location = 0) uniform vec3 webgl_b;\nuniform float webgl_a_extra;\n"
        "void main(){ float x = webgl_a; }\n");
    EXPECT_EQ(std::ranges::count(result, '\n'), std::ranges::count(source, '\n'));
}

TEST(ExplicitUniformLocations, SplitsDeclaratorsAndPreservesCommentsAndArrays)
{
    const std::map<std::string, std::string> names {
        {"iChannelTime", "mappedTime"}, {"iTime", "mappedScalar"}, {"privateName", "mappedInternal"},
    };
    const std::string source = "uniform /* type */ float other, /* array */ mappedTime [ 4 ],\n"
        " mappedScalar;\nuniform int mappedInternal;\nuniform float unused, another;\n";
    const auto result = assignUniformLocations(source, names, "privateName");
    EXPECT_EQ(result, "uniform /* type */ float other; layout(location = 8) uniform float  /* array */ "
        "mappedTime [ 4 ]; layout(location = 1) uniform float \n mappedScalar;\n"
        "layout(location = 20) uniform int mappedInternal;\nuniform float unused, another;\n");
    EXPECT_EQ(std::ranges::count(result, '\n'), std::ranges::count(source, '\n'));
}

TEST(ExplicitUniformLocations, LocationsDoNotOverlap)
{
    constexpr std::array locations {
        UniformLocations::Resolution, UniformLocations::Time, UniformLocations::TimeDelta,
        UniformLocations::FrameRate, UniformLocations::SampleRate, UniformLocations::Frame,
        UniformLocations::Mouse, UniformLocations::Date,
        UniformLocations::ChannelTime, UniformLocations::ChannelTime + 1, UniformLocations::ChannelTime + 2,
        UniformLocations::ChannelTime + 3, UniformLocations::ChannelResolution,
        UniformLocations::ChannelResolution + 1, UniformLocations::ChannelResolution + 2,
        UniformLocations::ChannelResolution + 3, UniformLocations::Channel0, UniformLocations::Channel1,
        UniformLocations::Channel2, UniformLocations::Channel3, UniformLocations::Internal,
    };
    auto sorted = locations;
    std::ranges::sort(sorted);
    EXPECT_EQ(std::ranges::adjacent_find(sorted), sorted.end());
}
