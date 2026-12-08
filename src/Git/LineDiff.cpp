#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <git2.h>

#include "LineDiff.hpp"


namespace Ftoy::Git
{

struct DiffState
{
    std::vector<LineChange> changes;
    std::size_t line = 0;
    std::size_t removed = 0;
    std::size_t added = 0;
    bool failed = false;
};

static void append(DiffState& state, const LineChangeKind kind, const std::size_t line, const std::size_t count)
{
    if (count == 0)
        return;
    if (!state.changes.empty())
    {
        auto& last = state.changes.back();
        if (last.kind == kind && ((kind != LineChangeKind::Deleted && last.firstLine + last.count == line) ||
            (kind == LineChangeKind::Deleted && last.firstLine == line)))
        {
            last.count += count;
            return;
        }
    }
    state.changes.emplace_back(kind, line, count);
}

static void flush(DiffState& state)
{
    const auto paired = std::min(state.removed, state.added);
    append(state, LineChangeKind::Modified, state.line, paired);
    append(state, LineChangeKind::Added, state.line + paired, state.added - paired);
    append(state, LineChangeKind::Deleted, state.line + paired, state.removed - paired);
    state.line += state.added;
    state.removed = 0;
    state.added = 0;
}

static int onHunk(const git_diff_delta*, const git_diff_hunk* hunk, void* payload)
{
    auto& state = *static_cast<DiffState*>(payload);
    try
    {
        flush(state);
        state.line = static_cast<std::size_t>(hunk->new_lines == 0 ? hunk->new_start : hunk->new_start - 1);
        return 0;
    }
    catch (...)
    {
        state.failed = true;
        return -1;
    }
}

static int onLine(const git_diff_delta*, const git_diff_hunk*, const git_diff_line* line, void* payload)
{
    auto& state = *static_cast<DiffState*>(payload);
    try
    {
        if (line->origin == GIT_DIFF_LINE_DELETION)
            ++state.removed;
        else if (line->origin == GIT_DIFF_LINE_ADDITION)
            ++state.added;
        else if (line->origin == GIT_DIFF_LINE_CONTEXT)
        {
            flush(state);
            ++state.line;
        }
        return 0;
    }
    catch (...)
    {
        state.failed = true;
        return -1;
    }
}

static std::string normalize(const std::string_view input)
{
    std::string result;
    result.reserve(input.size() + 1);
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        if (input[i] == '\r' && i + 1 < input.size() && input[i + 1] == '\n')
            continue;
        result += input[i];
    }
    if (!result.empty() && result.back() == '\n')
        result.pop_back();
    if (!result.empty() && result.find_first_not_of('\n') != std::string::npos)
        result += '\n';
    return result;
}

std::size_t logicalLineCount(const std::string_view text)
{
    auto lines = std::size_t{0};
    auto hasContent = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '\n')
            ++lines;
        else if (text[i] != '\r' || i + 1 == text.size() || text[i + 1] != '\n')
            hasContent = true;
    }
    if (!text.empty() && text.back() == '\n')
        --lines;
    return lines + (hasContent ? 1 : 0);
}

LineDiffResult diffLines(const std::string_view baseline, const std::string_view current)
{
    if (baseline.find('\0') != std::string_view::npos || current.find('\0') != std::string_view::npos)
        return {};
    try
    {
        const auto oldText = normalize(baseline);
        const auto newText = normalize(current);
        git_diff_options options = GIT_DIFF_OPTIONS_INIT;
        options.flags |= GIT_DIFF_FORCE_TEXT;
        options.context_lines = 0;
        options.interhunk_lines = 0;
        DiffState state;
        const auto result = git_diff_buffers(oldText.data(), oldText.size(), nullptr, newText.data(), newText.size(),
            nullptr, &options, nullptr, nullptr, onHunk, onLine, &state);
        if (result < 0 || state.failed)
            return {};
        flush(state);
        return { true, std::move(state.changes) };
    }
    catch (...)
    {
        return {};
    }
}

}
