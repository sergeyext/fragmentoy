#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Project/Project.hpp"

namespace Ftoy::App
{
class ProjectSession;
struct ChannelSourceValue
{
    Project::ChannelSource type = Project::ChannelSource::None;
    std::string assetId;
    std::string assetPath;
    int buffer = -1;
};
struct ChannelPatch
{
    std::optional<ChannelSourceValue> source;
    std::optional<bool> repeat;
    std::optional<Project::ProjectSampler::Filter> filter;
    std::optional<int> anisotropy;
    std::optional<bool> flipY;
};
struct SamplerApplicability
{
    bool filter = false;
    bool repeat = false;
    bool anisotropy = false;
};
SamplerApplicability samplerApplicability(Project::ChannelSource source);
std::vector<std::string> listPasses(const Project::Project& project);
void addPass(Project::Project& project, std::string_view pass, const std::string& bufferSource,
    const std::string& cubeSource, const std::string& soundSource = {}, const std::string& volumeSource = {});
void removePass(Project::Project& project, std::string_view pass);
Project::ProjectChannel& getChannel(Project::Project& project, std::string_view pass, int index);
Project::ProjectChannel makeChannelCandidate(const Project::Project& project,
    const Project::ProjectChannel& current, const ChannelPatch& patch);
ChannelPatch copyVideoBinding(const Project::ProjectChannel& channel);
void openProject(ProjectSession& session, const std::filesystem::path& path, bool discardUnsaved,
    bool requireAbsolute = true);
void reloadProject(ProjectSession& session, bool discardUnsaved);
void saveProject(ProjectSession& session, const std::filesystem::path& path = {}, bool requireAbsolute = true);
Project::SourceId setShaderSource(Project::Project& project, std::string_view pass, std::string code);
void removeBuffer(Project::Project& project, int index);
void removeCubeA(Project::Project& project);
} // namespace Ftoy::App
