#include <cmath>
#include <limits>
#include <optional>
#include <string>

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "Ui/PlaybackMetric.hpp"


class PlaybackMetricTest : public ::testing::Test
{
protected:
    ImGuiContext* previous = nullptr;
    ImGuiContext* context = nullptr;
    bool milliseconds = Ftoy::Ui::defaultShowFrameTime;
    std::optional<double> value = 12.346;
    Ftoy::Ui::PlaybackMetricRow row {};
    ImVec2 buttonMin {}, buttonMax {}, nextButtonMin {};
    std::string rendered;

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
    }

    void TearDown() override
    {
        ImGui::DestroyContext(context);
        ImGui::SetCurrentContext(previous);
    }

    void draw()
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({600, 300});
        ImGui::Begin("Metric fixture", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::Button("Pause");
        buttonMin = ImGui::GetItemRectMin();
        buttonMax = ImGui::GetItemRectMax();
        ImGui::SameLine();
        ImGui::LogToBuffer();
        row = Ftoy::Ui::drawPlaybackMetricRow(milliseconds, 1.25, value, 640, 360);
        rendered = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::SameLine();
        ImGui::Button("Record");
        nextButtonMin = ImGui::GetItemRectMin();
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

    ImVec2 metricCenter() const
    {
        return {(row.metricMin.x + row.metricMax.x) * 0.5f, (row.metricMin.y + row.metricMax.y) * 0.5f};
    }
};

TEST_F(PlaybackMetricTest, DefaultShowsMillisecondsAndClicksToggleReciprocal)
{
    EXPECT_TRUE(milliseconds);
    draw();
    EXPECT_NE(rendered.find("12.35 ms"), std::string::npos);
    const auto metric = metricCenter();
    mouse(metric, false);
    EXPECT_EQ(rendered, "1.25 s 12.35 ms\nClick to show fps 640 x 360");
    mouse(metric, true);
    EXPECT_FALSE(milliseconds);
    mouse(metric, false);
    EXPECT_EQ(rendered, "1.25 s 81.00 fps\nClick to show frame time 640 x 360");
    mouse(metricCenter(), true);
    EXPECT_TRUE(milliseconds);
    mouse(metricCenter(), false);
    EXPECT_NE(rendered.find("12.35 ms"), std::string::npos);
}

TEST_F(PlaybackMetricTest, UnavailableAndNonfiniteValuesNeverProduceInvalidText)
{
    for (const auto candidate : {std::optional<double>{}, std::optional<double>{0.0},
             std::optional<double>{-1.0}, std::optional<double>{std::numeric_limits<double>::infinity()},
             std::optional<double>{std::numeric_limits<double>::quiet_NaN()}})
    {
        SCOPED_TRACE(candidate.value_or(-100.0));
        value = candidate;
        for (const auto mode : {true, false})
        {
            milliseconds = mode;
            draw();
            EXPECT_NE(rendered.find(mode ? "-- ms" : "-- fps"), std::string::npos);
            EXPECT_EQ(rendered.find("nan"), std::string::npos);
            EXPECT_EQ(rendered.find("inf"), std::string::npos);
        }
    }
    milliseconds = true;
    value = 0.126;
    draw();
    EXPECT_NE(rendered.find("0.13 ms"), std::string::npos);
    value = 600.25;
    draw();
    EXPECT_NE(rendered.find("600.25 ms"), std::string::npos);
    milliseconds = false;
    draw();
    EXPECT_NE(rendered.find("1.67 fps"), std::string::npos);
    value = std::numeric_limits<double>::denorm_min();
    draw();
    EXPECT_NE(rendered.find("-- fps"), std::string::npos);
}

TEST_F(PlaybackMetricTest, RowUsesDoubleSpacingAndOutsideClicksLeaveModeUnchanged)
{
    ImGui::GetStyle().ItemSpacing.x = 11.0f;
    draw();
    const auto spacing = ImGui::GetStyle().ItemSpacing.x;
    EXPECT_NEAR(row.metricMin.x - row.timeMax.x, 2.0f * spacing, 0.01f);
    EXPECT_NEAR(row.resolutionMin.x - row.metricMax.x, 2.0f * spacing, 0.01f);
    EXPECT_NEAR(row.timeMin.x - buttonMax.x, spacing, 0.01f);
    EXPECT_NEAR(nextButtonMin.x - row.resolutionMax.x, spacing, 0.01f);
    EXPECT_GT(buttonMax.x - buttonMin.x, 0.0f);
    const ImVec2 outside {(row.resolutionMin.x + row.resolutionMax.x) * 0.5f,
        (row.resolutionMin.y + row.resolutionMax.y) * 0.5f};
    mouse(outside, false);
    mouse(outside, true);
    mouse(outside, false);
    EXPECT_TRUE(milliseconds);
}
