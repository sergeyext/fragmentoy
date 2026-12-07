#include "ProjectOperations.hpp"

#include <stdexcept>
#include <utility>
#include "ProjectSession.hpp"

namespace app
{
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
