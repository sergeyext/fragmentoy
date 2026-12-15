#include <algorithm>
#include <string>

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "App/CompilationState.hpp"
#include "Ui/CompilationConsole.hpp"
#include "Ui/SpirvOptionsMenu.hpp"


class CompilationConsoleTest : public ::testing::Test
{
protected:
    ImGuiContext* previous = nullptr;
    ImGuiContext* context = nullptr;
    Ftoy::App::CompilationOutput output;
    float fraction = 0.3f;
    Ftoy::Ui::CompilationConsoleLayout layout {};
    ImVec2 origin {}, toggle {}, error {}, input {}, inputMin {}, inputMax {}, statusMin {};
    std::string clipboard;

    void SetUp() override
    {
        previous = ImGui::GetCurrentContext();
        context = ImGui::CreateContext();
        ImGui::SetCurrentContext(context);
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {800, 600};
        io.DeltaTime = 1.0f / 60.0f;
        unsigned char* pixels = nullptr;
        int width = 0;
        int height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        auto& platform = ImGui::GetPlatformIO();
        platform.Platform_ClipboardUserData = &clipboard;
        platform.Platform_GetClipboardTextFn = [](ImGuiContext*)
        {
            auto* value = static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
            return value->c_str();
        };
        platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text)
        {
            auto* value = static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
            *value = text;
        };
    }

    void TearDown() override
    {
        ImGui::DestroyContext(context);
        ImGui::SetCurrentContext(previous);
    }

    static ImVec2 center(const ImVec2 min, const ImVec2 max)
    {
        return {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    }

    void draw(const ImVec2 size = {600, 450})
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(size);
        ImGui::Begin("Console fixture", nullptr, ImGuiWindowFlags_NoDecoration);
        const auto available = ImGui::GetContentRegionAvail();
        origin = ImGui::GetCursorScreenPos();
        layout = Ftoy::Ui::compilationConsoleLayout(available, ImGui::GetFrameHeight(),
            ImGui::GetStyle().ItemSpacing.y, fraction, output.open, false);
        Ftoy::Ui::drawCompilationConsole(layout, origin, available.x, fraction, output.text, ImGui::GetFont());
        if (layout.showOutput)
        {
            inputMin = ImGui::GetItemRectMin();
            inputMax = ImGui::GetItemRectMax();
            input = center(inputMin, inputMax);
        }
        ImGui::SetCursorScreenPos({origin.x, origin.y + available.y - layout.statusHeight});
        Ftoy::Ui::drawCompilationOutputButton(output);
        statusMin = ImGui::GetItemRectMin();
        toggle = center(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        ImGui::SameLine();
        Ftoy::Ui::drawCompilationErrorButton("3 errors", output);
        error = center(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        ImGui::End();
        ImGui::Render();
    }

    void mouse(const ImVec2 position, const bool down)
    {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(position.x, position.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        draw();
    }
};

TEST_F(CompilationConsoleTest, VisibilityButtonsPreserveLogAndCompilationResultsReplaceIt)
{
    EXPECT_FALSE(output.open);
    output.complete(true, "");
    EXPECT_FALSE(output.open);
    draw();
    mouse(toggle, false);
    mouse(toggle, true);
    mouse(toggle, false);
    EXPECT_TRUE(output.open);
    output.complete(false, "first error");
    ASSERT_TRUE(output.open);
    EXPECT_EQ(output.text, "Compilation failed\n\nfirst error");
    mouse(toggle, true);
    mouse(toggle, false);
    EXPECT_FALSE(output.open);
    EXPECT_EQ(output.text, "Compilation failed\n\nfirst error");
    mouse(error, true);
    mouse(error, false);
    EXPECT_TRUE(output.open);
    output.complete(true, "");
    EXPECT_TRUE(output.open);
    EXPECT_EQ(output.text, "Compilation succeeded");
    output.open = false;
    output.complete(true, "", "new statistics");
    EXPECT_FALSE(output.open);
    EXPECT_EQ(output.text, "Compilation succeeded\n\nnew statistics");
}

TEST_F(CompilationConsoleTest, SplitterTracksMouseAndPreservesFractionAcrossSizes)
{
    output.open = true;
    output.text = "log";
    draw();
    EXPECT_FLOAT_EQ(layout.outputHeight, layout.splitHeight * 0.3f);
    EXPECT_LE(inputMax.y, statusMin.y);
    EXPECT_LE(origin.y + layout.contentHeight + layout.splitterHeight, inputMin.y);
    const auto splitter = ImVec2(origin.x + 20.0f, origin.y + layout.contentHeight + layout.splitterHeight * 0.5f);
    mouse(splitter, true);
    mouse({splitter.x, splitter.y - 50.0f}, true);
    EXPECT_GT(fraction, 0.3f);
    const auto chosen = fraction;
    mouse({splitter.x, splitter.y - 50.0f}, false);
    output.open = false;
    draw();
    EXPECT_FALSE(layout.showOutput);
    EXPECT_FLOAT_EQ(fraction, chosen);
    output.open = true;
    draw({700, 520});
    EXPECT_TRUE(layout.showOutput);
    EXPECT_NEAR(layout.outputHeight, layout.splitHeight * chosen, 0.01f);
    draw();
    const auto newSplitter = ImVec2(origin.x + 20.0f, origin.y + layout.contentHeight + layout.splitterHeight * 0.5f);
    mouse(newSplitter, false);
    mouse(newSplitter, true);
    mouse({newSplitter.x, newSplitter.y + 30.0f}, true);
    EXPECT_LT(fraction, chosen);
    mouse({newSplitter.x, newSplitter.y + 30.0f}, false);
    const auto smaller = Ftoy::Ui::compilationConsoleLayout({600, 20}, 20, 4, fraction, true, false);
    EXPECT_FALSE(smaller.showOutput);
    EXPECT_GE(smaller.contentHeight, 0.0f);
    const auto fullscreen = Ftoy::Ui::compilationConsoleLayout({600, 400}, 20, 4, fraction, true, true);
    EXPECT_TRUE(fullscreen.fullscreen);
    EXPECT_FALSE(fullscreen.showOutput);
    const auto restored = Ftoy::Ui::compilationConsoleLayout({600, 400}, 20, 4, fraction, true, false);
    EXPECT_FALSE(restored.fullscreen);
    EXPECT_TRUE(restored.showOutput);
    EXPECT_NEAR(restored.outputHeight, restored.splitHeight * fraction, 0.01f);
    const auto top = Ftoy::Ui::compilationConsoleLayout({600, 400}, 20, 4, 1.0f, true, false);
    const auto bottom = Ftoy::Ui::compilationConsoleLayout({600, 400}, 20, 4, 0.0f, true, false);
    EXPECT_FLOAT_EQ(top.contentHeight, top.minimumPaneHeight);
    EXPECT_FLOAT_EQ(bottom.outputHeight, bottom.minimumPaneHeight);
    EXPECT_LE(top.bodyHeight + top.statusHeight, 400.0f);
}

TEST_F(CompilationConsoleTest, ReadOnlyMultilineCanSelectAndCopyWithoutEditing)
{
    output.open = true;
    output.text = "first line\nsecond line\n";
    output.text += std::string(3000, 'x');
    const auto original = output.text;
    draw();
    mouse(input, true);
    mouse(input, false);
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    draw();
    io.AddKeyEvent(ImGuiKey_A, false);
    draw();
    io.AddKeyEvent(ImGuiKey_C, true);
    draw();
    io.AddKeyEvent(ImGuiKey_C, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    draw();
    EXPECT_EQ(clipboard, original);
    io.AddInputCharactersUTF8("replacement");
    draw();
    EXPECT_EQ(output.text, original);
}

TEST_F(CompilationConsoleTest, SpirvOptionsMenuDisablesAndChangesPreference)
{
    auto enabled = false;
    auto supported = true;
    auto saved = false;
    auto changes = 0;
    ImVec2 menu {}, checkbox {};
    auto menuDisabled = false;
    auto popupVertices = 0;
    const auto drawMenu = [&]
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({500, 300});
        ImGui::Begin("Menu fixture", nullptr, ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDecoration);
        if (ImGui::BeginMenuBar())
        {
            Ftoy::Ui::drawSpirvOptionsMenu({supported, enabled, Ftoy::Render::SpirvOptimization::Conservative,
                false, false, saved, [](auto) {}, [](bool) {}, [](bool) {},
                [&](const bool value) { saved = value; ++changes; }});
            menu = center(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            menuDisabled = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
            ImGui::EndMenuBar();
        }
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        if (!popups.empty() && popups.back().Window != nullptr)
        {
            const auto* window = popups.back().Window;
            popupVertices = window->DrawList->VtxBuffer.Size;
            checkbox = {window->Pos.x + window->Size.x * 0.5f,
                window->DC.CursorMaxPos.y - ImGui::GetTextLineHeight() * 0.5f};
        }
        ImGui::End();
        ImGui::Render();
    };
    const auto move = [&](const ImVec2 position, const bool down)
    {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(position.x, position.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        drawMenu();
    };
    drawMenu();
    EXPECT_TRUE(menuDisabled);
    move(menu, false);
    move(menu, true);
    move(menu, false);
    EXPECT_EQ(changes, 0);
    EXPECT_TRUE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
    enabled = true;
    drawMenu();
    EXPECT_FALSE(menuDisabled);
    move(menu, true);
    move(menu, false);
    ASSERT_FALSE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
    const auto uncheckedVertices = popupVertices;
    move(checkbox, false);
    move(checkbox, true);
    move(checkbox, false);
    EXPECT_EQ(changes, 1);
    EXPECT_TRUE(saved);
    move(menu, false);
    move(menu, true);
    move(menu, false);
    ASSERT_FALSE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
    EXPECT_GT(popupVertices, uncheckedVertices);
    move(checkbox, false);
    move(checkbox, true);
    move(checkbox, false);
    EXPECT_EQ(changes, 2);
    EXPECT_FALSE(saved);
    supported = false;
    drawMenu();
    EXPECT_TRUE(menuDisabled);
}
