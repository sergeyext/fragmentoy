#include <array>
#include <filesystem>
#include <string>

#include "ProjectIntegration.hpp"

using integration::Image;
using integration::ProjectTest;

class ArtifactIdentityTest : public ProjectTest, public ::testing::WithParamInterface<int> {};

TEST_P(ArtifactIdentityTest, ParameterizedPathsAreDistinct)
{
    const auto filename = integration::artifactDirectory().filename().string();
    EXPECT_NE(filename.find(GetParam() == 0 ? "~2f0" : "~2f1"), std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Instances, ArtifactIdentityTest, ::testing::Values(0, 1));

static Image image(const int width, const int height, const std::array<unsigned char, 4> color)
{
    Image result {width, height, {}};
    for (int i = 0; i < width * height; ++i)
        result.pixels.insert(result.pixels.end(), color.begin(), color.end());
    return result;
}

TEST_F(ProjectTest, ExactToleranceAndEveryComponent)
{
    const auto expected = image(2, 2, {10, 20, 30, 255});
    auto actual = expected;
    EXPECT_TRUE(integration::compareImages(actual, expected, 0).matches);
    actual.pixels[0] += 2;
    EXPECT_TRUE(integration::compareImages(actual, expected, 2).matches);
    auto result = integration::compareImages(actual, expected, 1);
    EXPECT_FALSE(result.matches);
    EXPECT_NE(result.details.find("1/4 (25.00%)"), std::string::npos);
    EXPECT_NE(result.details.find("(0,0)"), std::string::npos);
    EXPECT_NE(result.details.find("maximum absolute component error 2"), std::string::npos);
    actual = expected;
    actual.pixels[3] = 250;
    result = integration::compareImages(actual, expected, 0);
    EXPECT_FALSE(result.matches);
    EXPECT_EQ(result.diff.pixels[0], 20);
    EXPECT_EQ(result.diff.pixels[1], 20);
    EXPECT_EQ(result.diff.pixels[2], 20);
    actual.pixels[8] = 100;
    result = integration::compareImages(actual, expected, 0);
    EXPECT_NE(result.details.find("2/4 (50.00%)"), std::string::npos);
    EXPECT_NE(result.details.find("maximum absolute component error 90"), std::string::npos);
}

TEST_F(ProjectTest, CrossedSizeMismatchAndInvalidBuffers)
{
    const auto actual = image(3, 1, {1, 2, 3, 255});
    const auto expected = image(1, 3, {1, 2, 3, 255});
    const auto result = integration::compareImages(actual, expected, 0);
    EXPECT_FALSE(result.matches);
    EXPECT_NE(result.details.find("Size mismatch"), std::string::npos);
    EXPECT_NE(result.details.find("4/5 (80.00%)"), std::string::npos);
    EXPECT_NE(result.details.find("actual RGBA (1,2,3,255), expected RGBA absent"), std::string::npos);
    ASSERT_EQ(result.diff.width, 3);
    ASSERT_EQ(result.diff.height, 3);
    EXPECT_EQ(result.diff.pixels[4], 255); // actual-only is magenta
    EXPECT_EQ(result.diff.pixels[5], 0);
    EXPECT_EQ(result.diff.pixels[12], 0); // expected-only is cyan
    EXPECT_EQ(result.diff.pixels[13], 255);
    EXPECT_EQ(result.diff.pixels[16], 0); // neither image is black
    EXPECT_EQ(result.diff.pixels[17], 0);
    EXPECT_EQ(result.diff.pixels[18], 0);
    auto invalid = actual;
    invalid.pixels.pop_back();
    EXPECT_FALSE(integration::compareImages(invalid, expected, 0).matches);
    EXPECT_FALSE(integration::compareImages(actual, expected, -1).matches);
    EXPECT_FALSE(integration::compareImages({}, expected, 0).matches);
}

TEST_F(ProjectTest, ReportsAndWritesDecodableArtifactsAndCleansThem)
{
    const auto expected = image(2, 1, {10, 20, 30, 255});
    auto actual = expected;
    actual.pixels[0] = 30;
    Ftoy::App::AutomatedRun run;
    run.width = 2;
    run.height = 1;
    run.frames = 3;
    const auto directory = integration::artifactDirectory();
    ASSERT_FALSE(std::filesystem::exists(directory / "actual.png"));
    const auto result = integration::compareProjectImage(run, actual, expected, 0);
    ASSERT_FALSE(result);
    const std::string message = result.message();
    EXPECT_NE(message.find("Requested viewport 2x1"), std::string::npos);
    EXPECT_NE(message.find("completed frames 3, final iFrame 2"), std::string::npos);
    EXPECT_NE(message.find("actual RGBA (30,20,30,255)"), std::string::npos);
    EXPECT_NE(message.find("expected RGBA (10,20,30,255)"), std::string::npos);
    EXPECT_NE(message.find("1/2 (50.00%)"), std::string::npos);
    EXPECT_EQ(integration::loadPng(directory / "actual.png").pixels, actual.pixels);
    EXPECT_EQ(integration::loadPng(directory / "expected.png").pixels, expected.pixels);
    const auto diff = integration::loadPng(directory / "diff.png");
    ASSERT_EQ(diff.width, 2);
    ASSERT_EQ(diff.height, 1);
    EXPECT_EQ(diff.pixels[0], 80);
    EXPECT_EQ(diff.pixels[1], 0);
    EXPECT_EQ(diff.pixels[3], 255);
    integration::clearArtifacts();
    EXPECT_FALSE(std::filesystem::exists(directory / "actual.png"));
    EXPECT_FALSE(std::filesystem::exists(directory / "expected.png"));
    EXPECT_FALSE(std::filesystem::exists(directory / "diff.png"));
    EXPECT_TRUE(integration::compareProjectImage(run, expected, expected, 0));
    EXPECT_FALSE(std::filesystem::exists(directory / "actual.png"));
}

TEST_F(ProjectTest, LoadsIndependentCheckedInPng)
{
    const auto reference = integration::loadPng(std::filesystem::path(FRAGMENTOY_TEST_FIXTURES) /
        "comparator-reference.png");
    const Image expected {2, 1, {10, 20, 30, 255, 40, 50, 60, 255}};
    EXPECT_TRUE(integration::compareImages(reference, expected, 0).matches);
}

TEST_F(ProjectTest, SizeMismatchArtifactsUseUnionExtent)
{
    const auto actual = image(3, 1, {1, 2, 3, 255});
    const auto expected = image(1, 3, {1, 2, 3, 255});
    Ftoy::App::AutomatedRun run;
    run.width = 3;
    run.height = 1;
    run.frames = 1;
    const auto result = integration::compareProjectImage(run, actual, expected, 0);
    ASSERT_FALSE(result);
    EXPECT_NE(std::string(result.message()).find("Size mismatch"), std::string::npos);
    const auto directory = integration::artifactDirectory();
    EXPECT_EQ(integration::loadPng(directory / "actual.png").pixels, actual.pixels);
    EXPECT_EQ(integration::loadPng(directory / "expected.png").pixels, expected.pixels);
    const auto diff = integration::loadPng(directory / "diff.png");
    ASSERT_EQ(diff.width, 3);
    ASSERT_EQ(diff.height, 3);
    EXPECT_EQ(diff.pixels[4], 255);
    EXPECT_EQ(diff.pixels[13], 255);
    EXPECT_EQ(diff.pixels[16], 0);
    integration::clearArtifacts();
}

TEST_F(ProjectTest, RunsRealApplicationAndComparesInMemory)
{
    Ftoy::App::AutomatedRun run;
    run.width = 7;
    run.height = 3;
    run.frames = 1;
    run.delta = 0.125;
    const auto actual = integration::runProject("smoke/project.json", run);
    const auto expected = image(7, 3, {0, 0, 4, 255});
    EXPECT_TRUE(integration::compareProjectImage(run, actual, expected, 1));
    EXPECT_FALSE(std::filesystem::exists(integration::artifactDirectory() / "actual.png"));
}

TEST_F(ProjectTest, RealApplicationMismatchProducesArtifactsAndNextRunClearsThem)
{
    Ftoy::App::AutomatedRun run;
    run.width = 7;
    run.height = 3;
    run.frames = 1;
    const auto actual = integration::runProject("smoke/project.json", run);
    auto expected = image(7, 3, {0, 0, 4, 255});
    expected.pixels[0] = 100;
    const auto result = integration::compareProjectImage(run, actual, expected, 1);
    ASSERT_FALSE(result);
    EXPECT_NE(std::string(result.message()).find("first difference (0,0)"), std::string::npos);
    const auto directory = integration::artifactDirectory();
    EXPECT_EQ(integration::loadPng(directory / "actual.png").pixels, actual.pixels);
    EXPECT_EQ(integration::loadPng(directory / "expected.png").pixels, expected.pixels);
    EXPECT_EQ(integration::loadPng(directory / "diff.png").width, run.width);
    integration::clearArtifacts();
    expected.pixels[0] = 0;
    EXPECT_TRUE(integration::compareProjectImage(run, actual, expected, 1));
    EXPECT_FALSE(std::filesystem::exists(directory / "actual.png"));
    EXPECT_FALSE(std::filesystem::exists(directory / "expected.png"));
    EXPECT_FALSE(std::filesystem::exists(directory / "diff.png"));
}
