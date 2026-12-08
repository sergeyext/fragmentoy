#include <algorithm>
#include <span>
#include <vector>

#include "GutterGeometry.hpp"


namespace Ftoy::Ui
{

GutterColor gutterColor(const Git::LineChangeKind kind)
{
    if (kind == Git::LineChangeKind::Added)
        return { 82, 155, 96 };
    if (kind == Git::LineChangeKind::Modified)
        return { 69, 123, 208 };
    return { 146, 150, 157 };
}

std::vector<GutterMark> gutterMarks(const GutterRow& row, const std::size_t lineCount,
    const std::span<const Git::LineChange> markers, const GutterBounds clip, const float scale, const bool stale)
{
    auto output = std::vector<GutterMark>{};
    if (stale)
        return output;
    const auto width = 3.0f * scale;
    const auto left = row.x + (row.width - width) * 0.5f;
    for (const auto& marker : markers)
    {
        auto bounds = GutterBounds { left, row.y, left + width, row.y + row.height };
        if (marker.kind == Git::LineChangeKind::Deleted)
        {
            const auto beginning = marker.firstLine == row.line && row.first && marker.firstLine < lineCount;
            const auto ending = marker.firstLine == lineCount &&
                (lineCount == 0 ? row.line == 0 && row.first : row.line + 1 == lineCount && row.last);
            if (!beginning && !ending)
                continue;
            const auto y = row.y + (ending && lineCount != 0 ? row.height : 0.0f);
            bounds = { left - scale, y - 3.0f * scale, left + width + scale, y + 3.0f * scale };
        }
        else if (row.line >= lineCount || row.line < marker.firstLine ||
            row.line - marker.firstLine >= marker.count)
            continue;
        bounds.left = std::max(bounds.left, clip.left);
        bounds.right = std::min(bounds.right, clip.right);
        bounds.top = std::max(bounds.top, clip.top);
        bounds.bottom = std::min(bounds.bottom, clip.bottom);
        if (bounds.left < bounds.right && bounds.top < bounds.bottom)
            output.emplace_back(marker.kind, bounds);
    }
    return output;
}

}
