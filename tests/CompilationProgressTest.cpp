#include <limits>

#include <gtest/gtest.h>

#include "App/CompilationState.hpp"
#include "Render/ImageInputs.hpp"
#include "Render/ShaderPreparationWorker.hpp"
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

TEST(CompilationProgressTest, ReportsPerModuleBinaryMetricsAndBothTimings)
{
    Ftoy::Render::ImageProject project;
    project.buffers[1].emplace();
    project.cubeA.emplace();
    project.sound.emplace();
    project.volumeA.emplace();
    Ftoy::Render::ShaderPreparationResult prepared;
    prepared.shaders.resize(5);
    // Structurally sized instructions, independent of opcode semantics.
    const std::vector<std::uint32_t> raw {0x07230203u, 0x10000u, 0, 10, 0, 0x10000u, 0x20000u, 7};
    const std::vector<std::uint32_t> optimized {0x07230203u, 0x10000u, 0, 10, 0, 0x10000u};
    prepared.vertex.rawSpirv = raw;
    prepared.vertex.spirv = optimized;
    for (auto& shader : prepared.shaders)
    {
        shader.rawSpirv = raw;
        shader.spirv = optimized;
    }
    prepared.shaders[1].spirv = raw; // Image has different optimized metrics.
    const auto statistics = Ftoy::App::formatCompilationStatistics(4.56, 1.23, project, prepared);
    EXPECT_EQ(statistics,
        "Processed in 4.56 sec, compiled in 1.23 sec"
        "\n\nVertex\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 1 instructions, 24 bytes"
        "\n\nBufferB\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 1 instructions, 24 bytes"
        "\n\nImage\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 2 instructions, 32 bytes"
        "\n\nCubeA\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 1 instructions, 24 bytes"
        "\n\nSound\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 1 instructions, 24 bytes"
        "\n\nVolumeA\n  glslang SPIR-V: 2 instructions, 32 bytes\n  Optimized SPIR-V: 1 instructions, 24 bytes"
        "\n\nTotal\n  glslang SPIR-V: 12 instructions, 192 bytes\n  Optimized SPIR-V: 7 instructions, 152 bytes");
    Ftoy::App::CompilationOutput output;
    output.complete(true, "", statistics);
    EXPECT_FALSE(output.open);
    EXPECT_EQ(output.text, "Compilation succeeded\n\n" + statistics);
    output.complete(false, "full driver log", statistics);
    EXPECT_TRUE(output.open);
    EXPECT_EQ(output.text, "Compilation failed\n\n" + statistics + "\n\nfull driver log");
}

TEST(CompilationProgressTest, OmitsAbsentSpirvAndHandlesMalformedInstructionLengths)
{
    Ftoy::Render::ImageProject project;
    Ftoy::Render::ShaderPreparationResult prepared;
    prepared.shaders.resize(1);
    EXPECT_EQ(Ftoy::App::formatCompilationStatistics(0.25, 0.5, project, prepared),
        "Processed in 0.25 sec, compiled in 0.50 sec");
    prepared.shaders.front().rawSpirv = {0x07230203u, 0x10000u, 0, 10, 0, 0};
    prepared.shaders.front().spirv = {0x07230203u, 0x10000u, 0, 10, 0, 0x30000u};
    const auto statistics = Ftoy::App::formatCompilationStatistics(0, 0, project, prepared);
    EXPECT_NE(statistics.find("glslang SPIR-V: unknown instructions, 24 bytes"), std::string::npos);
    EXPECT_NE(statistics.find("Optimized SPIR-V: unknown instructions, 24 bytes"), std::string::npos);
    EXPECT_NE(statistics.find("\n\nTotal\n  glslang SPIR-V: unknown instructions, 24 bytes"
        "\n  Optimized SPIR-V: unknown instructions, 24 bytes"), std::string::npos);
}
