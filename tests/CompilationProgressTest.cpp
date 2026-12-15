#include <limits>

#include <gtest/gtest.h>

#include "App/CompilationState.hpp"
#include "Ui/CompilationProgress.hpp"


TEST(CompilationProgressTest, OnlyPendingAndRunningAreBusy)
{
    using Ftoy::App::CompilationState;
    using Ftoy::App::isCompilationBusy;
    EXPECT_TRUE(isCompilationBusy(CompilationState::Pending));
    EXPECT_TRUE(isCompilationBusy(CompilationState::Running));
    EXPECT_FALSE(isCompilationBusy(CompilationState::Succeeded));
    EXPECT_FALSE(isCompilationBusy(CompilationState::Failed));
    EXPECT_FALSE(isCompilationBusy(CompilationState::Superseded));
}

TEST(CompilationProgressTest, PulseIsSmoothBoundedAndPeriodic)
{
    EXPECT_FLOAT_EQ(Ftoy::Ui::compilationPulseAlpha(0.0), 0.25f);
    EXPECT_NEAR(Ftoy::Ui::compilationPulseAlpha(0.6), 0.7f, 0.0001f);
    EXPECT_NEAR(Ftoy::Ui::compilationPulseAlpha(0.3), Ftoy::Ui::compilationPulseAlpha(1.5), 0.0001f);
    EXPECT_NEAR(Ftoy::Ui::compilationPulseAlpha(0.0), Ftoy::Ui::compilationPulseAlpha(0.001), 0.0001f);
    EXPECT_FLOAT_EQ(Ftoy::Ui::compilationPulseAlpha(std::numeric_limits<double>::infinity()), 0.25f);
    for (auto i = 0; i <= 240; ++i)
    {
        const auto alpha = Ftoy::Ui::compilationPulseAlpha(i * 0.01);
        EXPECT_GE(alpha, 0.25f);
        EXPECT_LE(alpha, 0.7f);
    }
}

TEST(CompilationProgressTest, FormatsBothDurations)
{
    EXPECT_EQ(Ftoy::Ui::formatCompilationDurations(4.56, 1.23),
        "Processed in 4.56 sec, compiled in 1.23 sec");
    EXPECT_EQ(Ftoy::Ui::formatCompilationDurations(0.0, 0.0),
        "Processed in 0.00 sec, compiled in 0.00 sec");
}

TEST(CompilationProgressTest, OutputVisibilityAndBufferAreIndependent)
{
    Ftoy::App::CompilationOutput output;
    EXPECT_FALSE(output.open);
    EXPECT_TRUE(output.text.empty());
    output.complete(true, "");
    EXPECT_FALSE(output.open);
    EXPECT_EQ(output.text, "Compilation succeeded");
    output.complete(false, "driver log\nsecond line");
    EXPECT_TRUE(output.open);
    EXPECT_EQ(output.text, "Compilation failed\n\ndriver log\nsecond line");
    output.open = false;
    EXPECT_EQ(output.text, "Compilation failed\n\ndriver log\nsecond line");
    output.complete(true, "");
    EXPECT_FALSE(output.open);
    output.open = true;
    output.complete(true, "");
    EXPECT_TRUE(output.open);
}
