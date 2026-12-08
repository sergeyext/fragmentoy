#include <array>
#include <filesystem>
#include <fstream>
#include <system_error>

#include <nlohmann/json.hpp>

#include "App/ProjectSession.hpp"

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

TEST_F(ProjectTest, MigratedSamplerPreferencesSurviveSaveAndReopen)
{
    const auto projects = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS);
    const auto projectPath = projects / "sampler-migration/project.json";
    const auto directory = integration::artifactDirectory() / "saved-project";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    struct Cleanup
    {
        std::filesystem::path directory;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    } cleanup {directory};

    Ftoy::App::AutomatedRun run;
    run.width = 8;
    run.height = 4;
    run.frames = 2;
    // texelFetch isolates the orientation migration from driver-dependent anisotropic filtering.
    // The existing independently authored reference has the same channel and texel layout.
    const auto expected = integration::loadPng(projects / "texture2d/reference.png");
    EXPECT_TRUE(integration::compareProjectImage(run,
        integration::runProject("sampler-migration/project.json", run), expected, 0));

    Ftoy::App::ProjectSession session(projects.parent_path().parent_path() / "resources", projectPath);
    const auto original = session.getProject().image.channels;
    constexpr std::array requested {1, 16, 8, 4};
    for (std::size_t i = 0; i < original.size(); ++i)
    {
        EXPECT_EQ(original[i].sampler.anisotropy, requested[i]);
        EXPECT_EQ(original[i].flipY, i % 2 == 1);
        EXPECT_EQ(original[i].sampler.repeat, i >= 2);
        EXPECT_EQ(original[i].sampler.filter, Ftoy::Project::ProjectSampler::Filter::Nearest);
    }
    const auto savedPath = directory / "project.json";
    session.save(savedPath);
    std::ifstream saved(savedPath);
    ASSERT_TRUE(saved);
    const auto document = nlohmann::json::parse(saved);
    const auto& channels = document.at("passes").at("image").at("channels");
    for (std::size_t i = 0; i < original.size(); ++i)
    {
        EXPECT_EQ(channels[i].at("flipY"), i % 2 == 1);
        EXPECT_FALSE(channels[i].at("sampler").contains("flipY"));
        EXPECT_EQ(channels[i].at("sampler").at("anisotropy"), requested[i]);
    }
    session.open(savedPath);
    const auto& reopened = session.getProject().image.channels;
    for (std::size_t i = 0; i < original.size(); ++i)
    {
        EXPECT_EQ(reopened[i].sampler, original[i].sampler);
        EXPECT_EQ(reopened[i].flipY, original[i].flipY);
    }
    run.projectPath = savedPath;
    EXPECT_TRUE(integration::compareProjectImage(run, Ftoy::App::runAutomated(run), expected, 0));
}
