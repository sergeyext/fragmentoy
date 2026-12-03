#include <array>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <imgui.h>
#include <TextEditor.h>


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

    void draw(TextEditor& editor)
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize({500.0f, 300.0f});
        ImGui::Begin("Test editor");
        editor.Render("Editor", {400.0f, 150.0f});
        ImGui::End();
        ImGui::Render();
    }
};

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
