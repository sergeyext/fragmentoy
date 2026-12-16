#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <TextEditor.h>

#include "Ui/GutterGeometry.hpp"


class ShaderEditorLayoutTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {800.0f, 600.0f};
        io.DeltaTime = 1.0f / 60.0f;
        unsigned char* pixels = nullptr;
        int width = 0;
        int height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    }

    void TearDown() override
    {
        ImGui::DestroyContext();
    }

    void draw(TextEditor& editor, const float editorWidth = 400.0f, const float editorOffset = 0.0f)
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize({500.0f, 300.0f});
        ImGui::Begin("Test editor");
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + editorOffset);
        editor.Render("Editor", {editorWidth, 150.0f});
        ImGui::End();
        ImGui::Render();
    }
};

TEST_F(ShaderEditorLayoutTest, CurrentLineHighlightTracksEditorWidthPositionAndHorizontalScroll)
{
    TextEditor editor;
    editor.SetText(std::string(300, 'x') + "\nsecond");
    editor.SetWordWrapEnabled(false);
    editor.SetShowMiniMapEnabled(false);
    editor.SetShowCurrentLineHighlightEnabled(true);
    editor.SetCursor({1, 0});
    auto palette = TextEditor::GetDarkPalette();
    constexpr auto highlight = IM_COL32(19, 83, 157, 255);
    palette[static_cast<std::size_t>(TextEditor::Color::currentLineHighlight)] = highlight;
    editor.SetPalette(palette);
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    float expectedLeft = 0.0f, expectedRight = 0.0f, scrollX = 0.0f;
    bool requestScroll = false;
    editor.SetGutterRows([&](const auto& row)
    {
        expectedLeft = row.position.x + row.size.x +
            editor.GetTextLeftMargin() * ImGui::CalcTextSize("#").x;
        expectedRight = ImGui::GetWindowPos().x + ImGui::GetCurrentWindow()->InnerRect.GetWidth();
        scrollX = ImGui::GetScrollX();
        if (requestScroll)
            ImGui::SetScrollX(100.0f);
    });
    const auto checkHighlight = [&]
    {
        float left = std::numeric_limits<float>::max();
        float right = std::numeric_limits<float>::lowest();
        const auto* drawData = ImGui::GetDrawData();
        ASSERT_NE(drawData, nullptr);
        for (const auto* list : drawData->CmdLists)
            for (const auto& vertex : list->VtxBuffer)
                if (vertex.col == highlight)
                {
                    left = std::min(left, vertex.pos.x);
                    right = std::max(right, vertex.pos.x);
                }
        ASSERT_LT(left, right);
        EXPECT_NEAR(left, expectedLeft, 0.5f);
        EXPECT_NEAR(right, expectedRight, 0.5f);
    };

    draw(editor, 240.0f, 160.0f);
    checkHighlight();
    draw(editor, 360.0f, 40.0f);
    checkHighlight();
    draw(editor, 220.0f, 80.0f);
    checkHighlight();

    requestScroll = true;
    draw(editor, 360.0f, 40.0f);
    requestScroll = false;
    draw(editor, 360.0f, 40.0f);
    EXPECT_GT(scrollX, 0.0f);
    checkHighlight();
}

TEST_F(ShaderEditorLayoutTest, HighlightFollowsWrappedRowsAndExcludesAnnotationsAndSelection)
{
    TextEditor editor;
    editor.SetText(std::string(70, 'x') + "\nsecond\n" + std::string(80, '\n'));
    editor.SetWordWrapEnabled(true);
    editor.SetShowMiniMapEnabled(true);
    editor.SetShowCurrentLineHighlightEnabled(true);
    editor.SetCursor({0, 0});
    auto palette = TextEditor::GetDarkPalette();
    constexpr auto highlight = IM_COL32(19, 83, 157, 255);
    palette[static_cast<std::size_t>(TextEditor::Color::currentLineHighlight)] = highlight;
    editor.SetPalette(palette);
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    auto rows = std::vector<TextEditor::GutterRow> {};
    auto annotations = std::vector<TextEditor::AnnotationRow> {};
    auto innerRight = 0.0f;
    auto verticalScrollbar = false;
    editor.SetGutterRows([&](const auto& row)
    {
        rows.emplace_back(row);
        innerRight = ImGui::GetCurrentWindow()->InnerRect.Max.x;
        verticalScrollbar = ImGui::GetCurrentWindow()->ScrollbarY;
    });
    editor.SetAnnotationRows({2, 0}, [&](const auto& row) { annotations.emplace_back(row); });
    draw(editor, 260.0f, 120.0f);
    rows.clear();
    annotations.clear();
    draw(editor, 260.0f, 120.0f);
    ASSERT_GT(rows.size(), 1u);
    ASSERT_GE(annotations.size(), 1u);
    EXPECT_TRUE(verticalScrollbar);
    auto firstY = std::numeric_limits<float>::max();
    auto lastY = std::numeric_limits<float>::lowest();
    auto right = std::numeric_limits<float>::lowest();
    auto clipRight = std::numeric_limits<float>::lowest();
    const auto* data = ImGui::GetDrawData();
    ASSERT_NE(data, nullptr);
    for (const auto* list : data->CmdLists)
    {
        for (const auto& command : list->CmdBuffer)
        {
            for (auto index = command.IdxOffset; index < command.IdxOffset + command.ElemCount; ++index)
            {
                const auto& vertex = list->VtxBuffer[command.VtxOffset + list->IdxBuffer[index]];
                if (vertex.col != highlight)
                    continue;
                firstY = std::min(firstY, vertex.pos.y);
                lastY = std::max(lastY, vertex.pos.y);
                right = std::max(right, vertex.pos.x);
                clipRight = std::max(clipRight, command.ClipRect.z);
            }
        }
    }
    ASSERT_LT(firstY, lastY);
    EXPECT_NEAR(firstY, rows.front().position.y, 0.5f);
    EXPECT_NEAR(lastY, annotations.front().position.y, 0.5f);
    EXPECT_GT(lastY - firstY, editor.GetLineHeight());
    EXPECT_LT(right, innerRight);
    EXPECT_GE(clipRight, right);
    EXPECT_LT(clipRight, innerRight);
    editor.SelectRegion({0, 0}, {0, 4});
    ASSERT_TRUE(editor.AnyCursorHasSelection());
    draw(editor, 260.0f, 120.0f);
    data = ImGui::GetDrawData();
    ASSERT_NE(data, nullptr);
    for (const auto* list : data->CmdLists)
        for (const auto& vertex : list->VtxBuffer)
            EXPECT_NE(vertex.col, highlight);
}

TEST_F(ShaderEditorLayoutTest, AnnotationsReserveOnlyTheirOwnRows)
{
    TextEditor editor;
    const auto source = std::string("one\ntwo\nthree\nfour");
    editor.SetText(source);
    const auto originalText = editor.GetText();
    auto shown = std::vector<std::pair<std::size_t, std::size_t>>{};
    editor.SetAnnotationRows({0, 2, 0, 1}, [&](const auto& row)
    {
        shown.emplace_back(row.line, row.index);
    });
    draw(editor);
    const auto one = editor.DocPos2ScreenPos({0, 0}).y;
    const auto two = editor.DocPos2ScreenPos({1, 0}).y;
    const auto three = editor.DocPos2ScreenPos({2, 0}).y;
    const auto four = editor.DocPos2ScreenPos({3, 0}).y;
    const auto height = editor.GetLineHeight();
    EXPECT_FLOAT_EQ(two - one, height);
    EXPECT_FLOAT_EQ(three - two, 3.0f * height);
    EXPECT_FLOAT_EQ(four - three, height);
    EXPECT_EQ(shown, (std::vector<std::pair<std::size_t, std::size_t>>{{1, 0}, {1, 1}, {3, 0}}));
    EXPECT_EQ(editor.GetText(), originalText);
}

TEST_F(ShaderEditorLayoutTest, ReplacingScrolledAnnotatedTextKeepsEditorUsable)
{
    TextEditor editor;
    auto source = std::string{};
    for (int i = 0; i < 40; ++i)
        source += "line\n";
    editor.SetText(source);
    auto rows = std::vector<std::size_t>(41, 0);
    rows[33] = 2;
    editor.SetAnnotationRows(rows, [](const auto&) {});
    draw(editor);
    editor.ScrollToLine(39, TextEditor::Scroll::alignBottom);
    draw(editor);
    draw(editor);
    ASSERT_FALSE(editor.IsDocPosVisible({0, 0}));
    ASSERT_TRUE(editor.IsDocPosVisible({39, 0}));
    editor.ReplaceAllText("short\nsource");
    editor.SetAnnotationRows({}, {});
    draw(editor);
    EXPECT_EQ(editor.GetText(), "short\nsource\n");
    EXPECT_EQ(editor.GetLineCount(), 2u);
}

TEST_F(ShaderEditorLayoutTest, GutterRowsFollowWrappedCodeAndSkipAnnotations)
{
    TextEditor editor;
    editor.SetWordWrapEnabled(true);
    editor.SetText(std::string(180, 'a') + "\nsecond\nthird");
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    editor.SetAnnotationRows({1, 0, 0}, [](const auto&) {});
    auto rows = std::vector<TextEditor::GutterRow>{};
    editor.SetGutterRows([&](const auto& row) { rows.emplace_back(row); });
    draw(editor);
    const auto original = editor.GetText();
    ASSERT_GE(rows.size(), 4u);
    EXPECT_EQ(rows.front().line, 0u);
    EXPECT_TRUE(rows.front().first);
    EXPECT_FALSE(rows.front().last);
    auto lastFirstLine = std::size_t{0};
    while (lastFirstLine + 1 < rows.size() && rows[lastFirstLine + 1].line == 0)
        ++lastFirstLine;
    EXPECT_TRUE(rows[lastFirstLine].last);
    ASSERT_LT(lastFirstLine + 1, rows.size());
    EXPECT_EQ(rows[lastFirstLine + 1].line, 1u);
    EXPECT_FLOAT_EQ(rows[lastFirstLine + 1].position.y - rows[lastFirstLine].position.y,
        2.0f * editor.GetLineHeight());
    for (const auto& row : rows)
        EXPECT_FLOAT_EQ(row.position.x, rows.front().position.x);
    EXPECT_EQ(editor.GetText(), original);
}

TEST_F(ShaderEditorLayoutTest, GutterRowsTrackScrollingAndTextReplacement)
{
    TextEditor editor;
    auto source = std::string{};
    for (int i = 0; i < 60; ++i)
        source += "line " + std::to_string(i) + "\n";
    editor.SetText(source);
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    auto rows = std::vector<TextEditor::GutterRow>{};
    editor.SetGutterRows([&](const auto& row) { rows.emplace_back(row); });
    draw(editor);
    ASSERT_FALSE(rows.empty());
    const auto x = rows.front().position.x;
    editor.ScrollToLine(45, TextEditor::Scroll::alignBottom);
    rows.clear();
    draw(editor);
    rows.clear();
    draw(editor);
    ASSERT_FALSE(rows.empty());
    EXPECT_GT(rows.front().line, 0u);
    EXPECT_FLOAT_EQ(rows.front().position.x, x);
    editor.ReplaceAllText("short");
    rows.clear();
    draw(editor);
    rows.clear();
    draw(editor);
    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(rows.front().line, 0u);
    EXPECT_EQ(editor.GetText(), "short\n");
}

TEST_F(ShaderEditorLayoutTest, GutterStaysFixedDuringHorizontalScroll)
{
    TextEditor editor;
    editor.SetText(std::string(300, 'x'));
    editor.SetLineDecorator(1, [](TextEditor::Decorator&) {});
    auto positions = std::vector<float>{};
    bool scroll = false;
    editor.SetGutterRows([&](const auto& row)
    {
        positions.emplace_back(row.position.x);
        if (scroll)
            ImGui::SetScrollX(200.0f);
    });
    draw(editor);
    ASSERT_FALSE(positions.empty());
    const auto x = positions.front();
    scroll = true;
    positions.clear();
    draw(editor);
    positions.clear();
    draw(editor);
    ASSERT_FALSE(positions.empty());
    EXPECT_FLOAT_EQ(positions.front(), x);
}

TEST(GutterGeometryTest, DeletedBoundariesAndEmptyDocument)
{
    using enum Ftoy::Git::LineChangeKind;
    const Ftoy::Ui::GutterBounds clip { 0, 0, 100, 100 };
    const std::vector<Ftoy::Git::LineChange> deleted { { Deleted, 0, 1 }, { Deleted, 1, 1 }, { Deleted, 2, 1 } };
    const Ftoy::Ui::GutterRow first { 0, true, true, 10, 10, 10, 10 };
    const Ftoy::Ui::GutterRow second { 1, true, true, 10, 20, 10, 10 };
    const auto top = Ftoy::Ui::gutterMarks(first, 2, deleted, clip, 1, false);
    const auto rest = Ftoy::Ui::gutterMarks(second, 2, deleted, clip, 1, false);
    ASSERT_EQ(top.size(), 1u);
    ASSERT_EQ(rest.size(), 2u);
    EXPECT_FLOAT_EQ(top[0].bounds.top, 7);
    EXPECT_FLOAT_EQ(rest[0].bounds.top, 17);
    EXPECT_FLOAT_EQ(rest[1].bounds.top, 27);
    const auto empty = Ftoy::Ui::gutterMarks(first, 0, std::span(deleted).first(1), clip, 1, false);
    ASSERT_EQ(empty.size(), 1u);
    EXPECT_FLOAT_EQ(empty[0].bounds.top, 7);
}

TEST(GutterGeometryTest, ClipsCoexistingMarksAndSuppressesStale)
{
    using enum Ftoy::Git::LineChangeKind;
    const Ftoy::Ui::GutterRow row { 1, true, true, 10, 20, 10, 10 };
    const Ftoy::Ui::GutterBounds clip { 0, 22, 100, 28 };
    const std::vector<Ftoy::Git::LineChange> changes { { Modified, 1, 1 }, { Deleted, 1, 1 } };
    const auto marks = Ftoy::Ui::gutterMarks(row, 2, changes, clip, 1, false);
    ASSERT_EQ(marks.size(), 2u);
    EXPECT_EQ(marks[0].kind, Modified);
    EXPECT_FLOAT_EQ(marks[0].bounds.top, 22);
    EXPECT_FLOAT_EQ(marks[0].bounds.bottom, 28);
    EXPECT_EQ(marks[1].kind, Deleted);
    EXPECT_FLOAT_EQ(marks[1].bounds.top, 22);
    EXPECT_FLOAT_EQ(marks[1].bounds.bottom, 23);
    EXPECT_TRUE(Ftoy::Ui::gutterMarks(row, 2, changes, clip, 1, true).empty());
    const auto added = Ftoy::Ui::gutterColor(Added);
    const auto modified = Ftoy::Ui::gutterColor(Modified);
    const auto deleted = Ftoy::Ui::gutterColor(Deleted);
    EXPECT_EQ(added.green, 155);
    EXPECT_EQ(modified.blue, 208);
    EXPECT_EQ(deleted.red, 146);
}

TEST_F(ShaderEditorLayoutTest, DecoratorUserDataUsesDocumentLineAfterAnnotations)
{
    TextEditor editor;
    editor.SetText("first\nsecond");
    int first = 1;
    int second = 2;
    editor.SetUserData(0, &first);
    editor.SetUserData(1, &second);
    editor.SetAnnotationRows({1, 0}, [](const auto&) {});
    auto data = std::vector<void*>{};
    editor.SetLineDecorator(1, [&](const auto& row) { data.emplace_back(row.userData); });
    draw(editor);
    ASSERT_EQ(data.size(), 2u);
    EXPECT_EQ(data[0], &first);
    EXPECT_EQ(data[1], &second);
}
