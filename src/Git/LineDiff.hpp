#pragma once

#include <cstddef>
#include <string_view>
#include <vector>


namespace Ftoy::Git
{

enum class LineChangeKind
{
    Added,
    Modified,
    Deleted
};

// Added and Modified cover [firstLine, firstLine + count). Deleted uses a boundary
// from 0 (before the first line) through N (after the last); count is removed lines.
struct LineChange
{
    LineChangeKind kind;
    std::size_t firstLine;
    std::size_t count;

    bool operator==(const LineChange&) const = default;
};

struct LineDiffResult
{
    bool success = false;
    std::vector<LineChange> changes;
};

// Number of content lines after applying the diff's newline normalization.
[[nodiscard]] std::size_t logicalLineCount(std::string_view text);

// Normalize CRLF and ignore one terminal LF on both inputs. Call with an active
// libgit2 lifetime, such as an existing GitRepository instance.
[[nodiscard]] LineDiffResult diffLines(std::string_view baseline, std::string_view current);

}
