#pragma once

#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include "app/Application.hpp"

namespace integration
{
using Image = render::CapturedImage;

struct Comparison
{
    bool matches = false;
    std::string details;
    Image diff;
};

// The directory is derived from the full GTest identity and contains only diagnostics for that test.
std::filesystem::path artifactDirectory();
void clearArtifacts();
Image runProject(const std::filesystem::path& relativePath, app::AutomatedRun configuration);
Image loadPng(const std::filesystem::path& path);
Comparison compareImages(const Image& actual, const Image& expected, int tolerance);
::testing::AssertionResult compareProjectImage(
    const app::AutomatedRun& configuration, const Image& actual, const Image& expected, int tolerance);

class ProjectTest : public ::testing::Test
{
protected:
    void SetUp() override { clearArtifacts(); }
};
} // namespace integration
