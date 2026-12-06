#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "git/LineDiff.hpp"


namespace ui
{

struct GutterRow
{
    std::size_t line;
    bool first;
    bool last;
    float x;
    float y;
    float width;
    float height;
};

struct GutterBounds
{
    float left;
    float top;
    float right;
    float bottom;
};

struct GutterColor
{
    unsigned char red;
    unsigned char green;
    unsigned char blue;
};

GutterColor gutterColor(git::LineChangeKind kind);

struct GutterMark
{
    git::LineChangeKind kind;
    GutterBounds bounds;
};

// Produces visible geometry for one editor row. Empty documents have one editor row.
std::vector<GutterMark> gutterMarks(const GutterRow& row, std::size_t lineCount,
    std::span<const git::LineChange> markers, GutterBounds clip, float scale, bool stale);

}
