#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "git/GitRepository.hpp"
#include "git/LineDiff.hpp"


TEST(LineDiffTest, LogicalLineCountMatchesNormalizedDiff)
{
    struct Case
    {
        std::string_view text;
        std::size_t lines;
    };
    const std::vector<Case> cases {
        { "", 0 }, { "\n", 0 }, { "\n\n", 1 }, { "\n\n\n", 2 },
        { "\r\n", 0 }, { "\r\n\r\n", 1 }, { "\r", 1 }, { "\r\r", 1 },
        { "\r\n\r", 2 }, { "a", 1 }, { "a\n", 1 }, { "a\r\n\r\n", 2 },
        { "\r\nhello\r\n", 2 }
    };
    git::GitRepository runtime;
    for (const auto& item : cases)
    {
        EXPECT_EQ(git::logicalLineCount(item.text), item.lines);
        const auto diff = git::diffLines("", item.text);
        ASSERT_TRUE(diff.success);
        if (item.lines == 0)
            EXPECT_TRUE(diff.changes.empty());
        else
            EXPECT_EQ(diff.changes, (std::vector<git::LineChange> {
                { git::LineChangeKind::Added, 0, item.lines } }));
    }
}

TEST(LineDiffTest, HandlesChangesAndBoundaries)
{
    git::GitRepository runtime;
    using enum git::LineChangeKind;
    struct Case
    {
        std::string_view before;
        std::string_view after;
        std::vector<git::LineChange> expected;
    };
    const std::vector<Case> cases {
        { "", "", {} },
        { "a\n", "a", {} },
        { "a\n", "a\nb\n", { { Added, 1, 1 } } },
        { "a\nb\n", "a\nx\n", { { Modified, 1, 1 } } },
        { "a\nb\n", "b\n", { { Deleted, 0, 1 } } },
        { "a\nb\nc\n", "a\nc\n", { { Deleted, 1, 1 } } },
        { "", "x\ny\n", { { Added, 0, 2 } } },
        { "", "\n", {} },
        { "", "\n\n", { { Added, 0, 1 } } },
        { "\n", "\n\n", { { Added, 0, 1 } } },
        { "", "\n\n\n", { { Added, 0, 2 } } },
        { "\n\n", "\n\n\n", { { Added, 1, 1 } } },
        { "\n\n", "x\n\n", { { Added, 0, 1 } } },
        { "x\n\n", "\n\n", { { Deleted, 0, 1 } } },
        { "a\nb\n", "a\n", { { Deleted, 1, 1 } } },
        { "a\nb\n", "", { { Deleted, 0, 2 } } },
        { "a\n", "x\ny\n", { { Modified, 0, 1 }, { Added, 1, 1 } } },
        { "a\nb\n", "x\n", { { Modified, 0, 1 }, { Deleted, 1, 1 } } },
        { "a\nb\nc\nd\n", "x\nb\nc\ny\n", { { Modified, 0, 1 }, { Modified, 3, 1 } } },
        { "a\r\nb\r\n", "a\nb\n", {} },
        { "a\n", "a\n\n", { { Added, 1, 1 } } },
        { "a b\n", "a  b\n", { { Modified, 0, 1 } } },
        { "тест\n", "тест!\n", { { Modified, 0, 1 } } }
    };
    for (const auto& item : cases)
    {
        const auto result = git::diffLines(item.before, item.after);
        ASSERT_TRUE(result.success) << item.before << " -> " << item.after;
        EXPECT_EQ(result.changes, item.expected) << item.before << " -> " << item.after;
    }
}

TEST(LineDiffTest, RejectsBinaryWithoutPartialChanges)
{
    git::GitRepository runtime;
    const auto result = git::diffLines(std::string_view("a\0b", 3), "text");
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(result.changes.empty());
}

TEST(LineDiffTest, RepeatedLinesAreDeterministicAndLargeInputWorks)
{
    git::GitRepository runtime;
    const auto first = git::diffLines("x\na\nx\na\nx\n", "x\na\na\nx\n");
    const auto second = git::diffLines("x\na\nx\na\nx\n", "x\na\na\nx\n");
    ASSERT_TRUE(first.success);
    EXPECT_EQ(first.changes, second.changes);
    ASSERT_EQ(first.changes.size(), 1);
    EXPECT_EQ(first.changes[0].kind, git::LineChangeKind::Deleted);
    EXPECT_EQ(first.changes[0].count, 1);
    std::string large;
    for (int i = 0; i < 10000; ++i)
        large += "line " + std::to_string(i) + "\n";
    const auto changed = large + "last\n";
    const auto result = git::diffLines(large, changed);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.changes, (std::vector<git::LineChange> { { git::LineChangeKind::Added, 10000, 1 } }));
}
