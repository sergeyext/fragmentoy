#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "project/Project.hpp"

namespace app
{
class ProjectSession;
struct ChannelSourceValue
{
    project::ChannelSource type = project::ChannelSource::None;
    std::string assetId;
    std::string assetPath;
    int buffer = -1;
};
struct ChannelPatch
{
    std::optional<ChannelSourceValue> source;
    std::optional<bool> repeat;
    std::optional<project::ProjectSampler::Filter> filter;
    std::optional<int> anisotropy;
};
struct SamplerApplicability
{
    bool filter = false;
    bool repeat = false;
    bool anisotropy = false;
};
SamplerApplicability samplerApplicability(project::ChannelSource source);
std::vector<std::string> listPasses(const project::Project& project);
void addPass(project::Project& project, std::string_view pass, const std::string& bufferSource,
    const std::string& cubeSource, const std::string& soundSource = {});
void removePass(project::Project& project, std::string_view pass);
project::ProjectChannel& getChannel(project::Project& project, std::string_view pass, int index);
project::ProjectChannel makeChannelCandidate(const project::Project& project,
    const project::ProjectChannel& current, const ChannelPatch& patch);
void openProject(ProjectSession& session, const std::filesystem::path& path, bool discardUnsaved,
    bool requireAbsolute = true);
void reloadProject(ProjectSession& session, bool discardUnsaved);
void saveProject(ProjectSession& session, const std::filesystem::path& path = {}, bool requireAbsolute = true);
project::SourceId setShaderSource(project::Project& project, std::string_view pass, std::string code);
void removeBuffer(project::Project& project, int index);
void removeCubeA(project::Project& project);
} // namespace app
