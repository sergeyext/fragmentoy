#include "ProjectOperations.hpp"

#include <stdexcept>
#include <utility>
#include "ProjectSession.hpp"

namespace app
{
SamplerApplicability samplerApplicability(const project::ChannelSource source)
{
    switch (source)
    {
    case project::ChannelSource::Texture2D:
    case project::ChannelSource::Buffer:
    case project::ChannelSource::Volume: return {true, true, true};
    case project::ChannelSource::Cubemap:
    case project::ChannelSource::CubeA: return {true, false, true};
    case project::ChannelSource::None:
    case project::ChannelSource::Keyboard: return {};
    }
    throw std::runtime_error("Invalid channel source");
}

static int bufferIndex(const std::string_view pass)
{
    return pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D'
        ? pass[6] - 'A' : -1;
}

std::vector<std::string> listPasses(const project::Project& project)
{
    std::vector<std::string> names;
    if (project.common) names.emplace_back("common");
    for (int i = 0; i < 4; ++i)
        if (project.buffers[i]) names.emplace_back(std::string("buffer") + char('A' + i));
    if (project.cubeA) names.emplace_back("cubeA");
    if (project.sound) names.emplace_back("sound");
    names.emplace_back("image");
    return names;
}

void addPass(project::Project& project, const std::string_view pass, const std::string& bufferSource,
    const std::string& cubeSource, const std::string& soundSource)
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
    if (pass == "sound")
    {
        if (project.sound) throw std::runtime_error("Sound pass already exists");
        project.sound.emplace().source = soundSource;
        return;
    }
    throw std::runtime_error("Cannot add mandatory Image or unknown pass");
}

static void clearReferences(project::Project& project, const project::ChannelSource source, const int buffer)
{
    const auto clear = [source, buffer](project::ProjectPass& pass)
    {
        for (auto& channel : pass.channels)
            if (channel.source == source && (source != project::ChannelSource::Buffer || channel.buffer == buffer))
            {
                channel.source = project::ChannelSource::None;
                channel.buffer = -1;
            }
    };
    clear(project.image);
    for (auto& pass : project.buffers)
        if (pass)
            clear(*pass);
    if (project.cubeA)
        clear(*project.cubeA);
    if (project.sound)
        clear(*project.sound);
}

void removeBuffer(project::Project& project, const int index)
{
    if (index < 0 || index >= static_cast<int>(project.buffers.size()))
        throw std::out_of_range("Invalid buffer index");
    project.buffers[index].reset();
    clearReferences(project, project::ChannelSource::Buffer, index);
}

void removeCubeA(project::Project& project)
{
    project.cubeA.reset();
    clearReferences(project, project::ChannelSource::CubeA, -1);
}

void removePass(project::Project& project, const std::string_view pass)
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
    if (pass == "sound")
    {
        if (!project.sound) throw std::runtime_error("Sound pass does not exist");
        project.sound.reset();
        return;
    }
    throw std::runtime_error("Cannot remove mandatory Image or unknown pass");
}

project::ProjectChannel& getChannel(project::Project& project, const std::string_view pass, const int index)
{
    if (index < 0 || index >= 4) throw std::runtime_error("Channel must be 0 through 3");
    if (pass == "image") return project.image.channels[index];
    if (pass == "cubeA" && project.cubeA) return project.cubeA->channels[index];
    if (pass == "sound" && project.sound) return project.sound->channels[index];
    const int buffer = bufferIndex(pass);
    if (buffer >= 0 && project.buffers[buffer]) return project.buffers[buffer]->channels[index];
    throw std::runtime_error("Render pass does not exist");
}

project::ProjectChannel makeChannelCandidate(const project::Project& project,
    const project::ProjectChannel& current, const ChannelPatch& patch)
{
    if (!patch.source && !patch.repeat && !patch.filter && !patch.anisotropy)
        throw std::runtime_error("Channel update is empty");
    auto candidate = current;
    if (patch.source)
    {
        const auto& source = *patch.source;
        const bool asset = source.type == project::ChannelSource::Texture2D ||
            source.type == project::ChannelSource::Cubemap || source.type == project::ChannelSource::Volume;
        if (asset ? (source.assetId.empty() == source.assetPath.empty()) :
            (!source.assetId.empty() || !source.assetPath.empty()))
            throw std::runtime_error("Invalid channel asset identity");
        if (source.type == project::ChannelSource::Buffer)
        {
            if (source.buffer < 0 || source.buffer >= 4 || !project.buffers[source.buffer])
                throw std::runtime_error("Referenced buffer is not enabled");
        }
        else if (source.buffer != -1) throw std::runtime_error("Unexpected buffer index");
        if (source.type == project::ChannelSource::CubeA && !project.cubeA)
            throw std::runtime_error("Cube A is not enabled");
        if (source.type < project::ChannelSource::None || source.type > project::ChannelSource::CubeA)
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
    if (patch.filter && (*patch.filter < project::ProjectSampler::Filter::Nearest ||
        *patch.filter > project::ProjectSampler::Filter::Mipmap)) throw std::runtime_error("Invalid filter");
    if (patch.repeat) candidate.sampler.repeat = *patch.repeat;
    if (patch.filter) candidate.sampler.filter = *patch.filter;
    if (patch.anisotropy) candidate.sampler.anisotropy = *patch.anisotropy;
    return candidate;
}

int setShaderSource(project::Project& project, const std::string_view pass, std::string code)
{
    if (pass == "image")
    {
        project.image.source = std::move(code);
        return 0;
    }
    if (pass == "common")
    {
        if (!project.common)
            throw std::runtime_error("Common pass does not exist");
        *project.common = std::move(code);
        return 5;
    }
    if (pass == "cubeA")
    {
        if (!project.cubeA)
            throw std::runtime_error("Cube A pass does not exist");
        project.cubeA->source = std::move(code);
        return 6;
    }
    if (pass == "sound")
    {
        if (!project.sound)
            throw std::runtime_error("Sound pass does not exist");
        project.sound->source = std::move(code);
        return 7;
    }
    if (pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D')
    {
        const int index = pass[6] - 'A';
        if (!project.buffers[index])
            throw std::runtime_error("Buffer pass does not exist");
        project.buffers[index]->source = std::move(code);
        return index + 1;
    }
    throw std::runtime_error("Unknown shader pass");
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
} // namespace app
