#include "ProjectOperations.hpp"

#include <stdexcept>
#include <utility>
#include "ProjectSession.hpp"

namespace Ftoy::App
{
SamplerApplicability samplerApplicability(const Project::ChannelSource source)
{
    switch (source)
    {
    case Project::ChannelSource::Texture2D:
    case Project::ChannelSource::Video:
    case Project::ChannelSource::Buffer:
    case Project::ChannelSource::Volume:
    case Project::ChannelSource::VolumeA: return {true, true, true};
    case Project::ChannelSource::Cubemap:
    case Project::ChannelSource::CubeA: return {true, false, true};
    case Project::ChannelSource::None:
    case Project::ChannelSource::Keyboard: return {};
    }
    throw std::runtime_error("Invalid channel source");
}

static int bufferIndex(const std::string_view pass)
{
    return pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D'
        ? pass[6] - 'A' : -1;
}

std::vector<std::string> listPasses(const Project::Project& project)
{
    std::vector<std::string> names;
    if (project.common) names.emplace_back("common");
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i]) names.emplace_back(std::string("buffer") + char('A' + i));
    if (project.cubeA) names.emplace_back("cubeA");
    if (project.volumeA) names.emplace_back("volumeA");
    if (project.sound) names.emplace_back("sound");
    names.emplace_back("image");
    return names;
}

void addPass(Project::Project& project, const std::string_view pass, const std::string& bufferSource,
    const std::string& cubeSource, const std::string& soundSource, const std::string& volumeSource)
{
    if (pass == "common")
    {
        if (project.common) throw std::runtime_error("Common pass already exists");
        project.common.emplace();
        return;
    }
    const int index = bufferIndex(pass);
    if (index >= 0)
    {
        if (project.buffers[index]) throw std::runtime_error("Buffer pass already exists");
        project.buffers[index].emplace().source = bufferSource;
        return;
    }
    if (pass == "cubeA")
    {
        if (project.cubeA) throw std::runtime_error("Cube A pass already exists");
        project.cubeA.emplace().source = cubeSource;
        return;
    }
    if (pass == "volumeA")
    {
        if (project.volumeA) throw std::runtime_error("Volume A pass already exists");
        project.volumeA.emplace().source = volumeSource;
        return;
    }
    if (pass == "sound")
    {
        if (project.sound) throw std::runtime_error("Sound pass already exists");
        project.sound.emplace().source = soundSource;
        return;
    }
    throw std::runtime_error("Cannot add mandatory Image or unknown pass");
}

static void clearReferences(Project::Project& project, const Project::ChannelSource source, const int buffer)
{
    const auto clear = [source, buffer](Project::ProjectPass& pass)
    {
        for (auto& channel : pass.channels)
            if (channel.source == source && (source != Project::ChannelSource::Buffer || channel.buffer == buffer))
            {
                channel.source = Project::ChannelSource::None;
                channel.buffer = -1;
            }
    };
    clear(project.image);
    for (auto& pass : project.buffers)
        if (pass)
            clear(*pass);
    if (project.cubeA)
        clear(*project.cubeA);
    if (project.volumeA)
        clear(*project.volumeA);
    if (project.sound)
        clear(*project.sound);
}

void removeBuffer(Project::Project& project, const int index)
{
    if (index < 0 || index >= static_cast<int>(project.buffers.size()))
        throw std::out_of_range("Invalid buffer index");
    project.buffers[index].reset();
    clearReferences(project, Project::ChannelSource::Buffer, index);
}

void removeCubeA(Project::Project& project)
{
    project.cubeA.reset();
    clearReferences(project, Project::ChannelSource::CubeA, -1);
}

void removePass(Project::Project& project, const std::string_view pass)
{
    if (pass == "common")
    {
        if (!project.common) throw std::runtime_error("Common pass does not exist");
        project.common.reset();
        return;
    }
    const int index = bufferIndex(pass);
    if (index >= 0)
    {
        if (!project.buffers[index]) throw std::runtime_error("Buffer pass does not exist");
        removeBuffer(project, index);
        return;
    }
    if (pass == "cubeA")
    {
        if (!project.cubeA) throw std::runtime_error("Cube A pass does not exist");
        removeCubeA(project);
        return;
    }
    if (pass == "volumeA")
    {
        if (!project.volumeA) throw std::runtime_error("Volume A pass does not exist");
        project.volumeA.reset();
        clearReferences(project, Project::ChannelSource::VolumeA, -1);
        return;
    }
    if (pass == "sound")
    {
        if (!project.sound) throw std::runtime_error("Sound pass does not exist");
        project.sound.reset();
        return;
    }
    throw std::runtime_error("Cannot remove mandatory Image or unknown pass");
}

Project::ProjectChannel& getChannel(Project::Project& project, const std::string_view pass, const int index)
{
    if (index < 0 || index >= 4) throw std::runtime_error("Channel must be 0 through 3");
    if (pass == "image") return project.image.channels[index];
    if (pass == "cubeA" && project.cubeA) return project.cubeA->channels[index];
    if (pass == "volumeA" && project.volumeA) return project.volumeA->channels[index];
    if (pass == "sound" && project.sound) return project.sound->channels[index];
    const int buffer = bufferIndex(pass);
    if (buffer >= 0 && project.buffers[buffer]) return project.buffers[buffer]->channels[index];
    throw std::runtime_error("Render pass does not exist");
}

Project::ProjectChannel makeChannelCandidate(const Project::Project& project,
    const Project::ProjectChannel& current, const ChannelPatch& patch)
{
    if (!patch.source && !patch.repeat && !patch.filter && !patch.anisotropy && !patch.flipY)
        throw std::runtime_error("Channel update is empty");
    auto candidate = current;
    if (patch.source)
    {
        const auto& source = *patch.source;
        const bool asset = source.type == Project::ChannelSource::Texture2D ||
            source.type == Project::ChannelSource::Cubemap || source.type == Project::ChannelSource::Volume ||
            source.type == Project::ChannelSource::Video;
        if (asset ? (source.assetId.empty() == source.assetPath.empty()) :
            (!source.assetId.empty() || !source.assetPath.empty()))
            throw std::runtime_error("Invalid channel asset identity");
        if (source.type == Project::ChannelSource::Buffer)
        {
            if (source.buffer < 0 || source.buffer >= 4 || !project.buffers[source.buffer])
                throw std::runtime_error("Referenced buffer is not enabled");
        }
        else if (source.buffer != -1) throw std::runtime_error("Unexpected buffer index");
        if (source.type == Project::ChannelSource::CubeA && !project.cubeA)
            throw std::runtime_error("Cube A is not enabled");
        if (source.type == Project::ChannelSource::VolumeA && !project.volumeA)
            throw std::runtime_error("Volume A is not enabled");
        if (source.type < Project::ChannelSource::None || source.type > Project::ChannelSource::Video)
            throw std::runtime_error("Invalid channel source");
        candidate.source = source.type;
        candidate.assetId = source.assetId;
        candidate.assetPath = source.assetPath;
        candidate.buffer = source.buffer;
    }
    const auto applicable = samplerApplicability(candidate.source);
    if ((patch.repeat && !applicable.repeat) || (patch.filter && !applicable.filter) ||
        (patch.anisotropy && !applicable.anisotropy))
        throw std::runtime_error("Sampler parameter is not applicable to channel source");
    if (patch.anisotropy && (*patch.anisotropy < 1 || *patch.anisotropy > 16))
        throw std::runtime_error("Anisotropy must be 1 through 16");
    if (patch.filter && (*patch.filter < Project::ProjectSampler::Filter::Nearest ||
        *patch.filter > Project::ProjectSampler::Filter::Mipmap)) throw std::runtime_error("Invalid filter");
    if (patch.repeat) candidate.sampler.repeat = *patch.repeat;
    if (patch.filter) candidate.sampler.filter = *patch.filter;
    if (patch.anisotropy) candidate.sampler.anisotropy = *patch.anisotropy;
    if (patch.flipY) candidate.flipY = *patch.flipY;
    return candidate;
}

ChannelPatch copyVideoBinding(const Project::ProjectChannel& channel)
{
    if (channel.source != Project::ChannelSource::Video)
        throw std::runtime_error("Only video bindings can be copied");
    ChannelPatch patch;
    patch.source = ChannelSourceValue {channel.source, channel.assetId, channel.assetPath, channel.buffer};
    patch.repeat = channel.sampler.repeat;
    patch.filter = channel.sampler.filter;
    patch.anisotropy = channel.sampler.anisotropy;
    patch.flipY = channel.flipY;
    return patch;
}

Project::SourceId setShaderSource(Project::Project& project, const std::string_view pass, std::string code)
{
    const auto id = Project::sourceIdForName(pass);
    if (!id)
        throw std::runtime_error("Unknown shader pass");
    auto* source = project.getSource(*id);
    if (!source)
        throw std::runtime_error("Shader pass does not exist: " + std::string(pass));
    *source = std::move(code);
    return *id;
}

void openProject(ProjectSession& session, const std::filesystem::path& path, const bool discardUnsaved,
    const bool requireAbsolute)
{
    if (requireAbsolute && !path.is_absolute())
        throw std::runtime_error("Project path must be absolute");
    if (session.isDirty() && !discardUnsaved)
        throw std::runtime_error("Project has unsaved changes; set discard_unsaved to true to continue");
    session.open(path);
}

void reloadProject(ProjectSession& session, const bool discardUnsaved)
{
    const auto path = session.getPath();
    if (path.empty())
        throw std::runtime_error("Project has no path; save or open a project before reloading");
    openProject(session, path, discardUnsaved, false);
}

void saveProject(ProjectSession& session, const std::filesystem::path& path, const bool requireAbsolute)
{
    const auto& target = path.empty() ? session.getPath() : path;
    if (target.empty())
        throw std::runtime_error("Project has no path; provide an absolute save path");
    if (requireAbsolute && !path.empty() && !target.is_absolute())
        throw std::runtime_error("Project path must be absolute");
    session.save(target);
}
} // namespace Ftoy::App
