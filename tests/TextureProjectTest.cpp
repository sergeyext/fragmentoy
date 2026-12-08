#include <filesystem>

#include "ProjectIntegration.hpp"


using integration::ProjectTest;

TEST_F(ProjectTest, TextureChannelsMatchIndependentGolden)
{
    Ftoy::App::AutomatedRun run;
    run.width = 8;
    run.height = 4;
    run.frames = 2;
    const auto actual = integration::runProject("texture2d/project.json", run);
    const auto expected = integration::loadPng(std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) /
        "texture2d/reference.png");
    // The 2x2 source is red/green on top and blue/yellow below. Each pair of output columns
    // samples one binding: clamp/unflipped, clamp/flipped, repeat/unflipped, repeat/flipped.
    // Their u values are 0.25 and 1.25; alternating rows sample v 0.75 and 0.25, top first.
    // Exact primary colors are representable in RGBA8; no tolerance is needed.
    EXPECT_TRUE(integration::compareProjectImage(run, actual, expected, 0));
}
