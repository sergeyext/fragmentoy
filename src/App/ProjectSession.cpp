#include <algorithm>
#include <cassert>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "Assets/ChannelAssets.hpp"
#include "Project/ProjectFile.hpp"
#include "Project/ProjectPaths.hpp"
#include "Render/ImageInputs.hpp"

#include "ProjectSession.hpp"


namespace Ftoy::App
{
static std::string loadDefaultSource(const std::filesystem::path& path, const std::string& name)
{
    auto file = std::ifstream(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open default " + name + " shader: " + Project::pathUtf8(path));
    auto source = std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad())
        throw std::runtime_error("Cannot read default " + name + " shader: " + Project::pathUtf8(path));
    return source;
}

std::string loadDefaultVolumeSource(const std::filesystem::path& resources)
{
    return loadDefaultSource(resources / "default_project" / "volume-a.glsl", "Volume A");
}

std::string loadDefaultSoundSource(const std::filesystem::path& resources)
{
    return loadDefaultSource(resources / "default_project" / "sound.glsl", "Sound");
}

std::string loadDefaultCubeSource(const std::filesystem::path& resources)
{
    return loadDefaultSource(resources / "default_project" / "cube-a.glsl", "Cube A");
}

std::string loadDefaultBufferSource(const std::filesystem::path& resources)
{
    return loadDefaultSource(resources / "default_project" / "default_buffer.glsl", "Buffer");
}

static std::string currentLocalDate()
{
    const auto now = std::time(nullptr);
    const auto* local = std::localtime(&now);
    char date[11] {};
    if (!local || std::strftime(date, sizeof(date), "%Y-%m-%d", local) == 0)
        throw std::runtime_error("Cannot determine the project creation date");
    return date;
}

static bool pathEntryExists(const std::filesystem::path& path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error && error != std::errc::no_such_file_or_directory)
        throw std::filesystem::filesystem_error("Cannot inspect destination", path, error);
    return std::filesystem::exists(status) || std::filesystem::is_symlink(status);
}

static void prepareSaveAs(
    Project::Project& candidate,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath)
{
    if (pathEntryExists(newPath))
        throw std::runtime_error("Save As destination already exists: " + newPath.string());
    const auto directory = newPath.parent_path() / (newPath.filename().native() +
                                                     std::filesystem::path(".sources").native());
    if (pathEntryExists(directory) && !std::filesystem::is_directory(directory))
        throw std::runtime_error("Save As shader directory is not a directory: " + directory.string());

    const auto defaults = Project::Project {};
    auto protectedPaths = std::set<std::filesystem::path> { std::filesystem::weakly_canonical(oldPath),
                                                            std::filesystem::weakly_canonical(newPath) };
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
    {
        const auto id = static_cast<Project::SourceId>(i);
        if (candidate.getSource(id) != nullptr)
            protectedPaths.insert(std::filesystem::weakly_canonical(oldPath.parent_path() /
                                                                    Project::utf8Path(candidate.getSourceFile(id))));
    }
    for (std::size_t i = 0; i < Project::sourceCount; ++i)
    {
        const auto id = static_cast<Project::SourceId>(i);
        const auto relative = std::filesystem::path(directory.filename()) / Project::utf8Path(defaults.getSourceFile(id));
        candidate.getSourceFile(id) = Project::pathUtf8(relative);
        if (candidate.getSource(id) == nullptr)
            continue;
        const auto destination = newPath.parent_path() / relative;
        if (pathEntryExists(destination) ||
            !protectedPaths.insert(std::filesystem::weakly_canonical(destination)).second)
            throw std::runtime_error("Save As shader destination already exists or aliases a project file: " +
                                     destination.string());
    }
}

ProjectSession::ProjectSession(const std::filesystem::path& resources, const std::filesystem::path& initialPath)
    : resources(resources), assets(Assets::channelAssets(resources))
{
    for (auto& asset : assets)
        asset.path = std::filesystem::weakly_canonical(asset.path);
    catalogSize = assets.size();
    if (initialPath.empty())
        create();
    else
        open(initialPath);
}

Project::Project& ProjectSession::getProject()
{
    return project;
}

const Project::Project& ProjectSession::getProject() const
{
    return project;
}

const Project::Project& ProjectSession::getSavedProject() const
{
    return savedProject;
}

const std::vector<Project::FileRevision>& ProjectSession::getFileRevisions() const
{
    return fileRevisions;
}

std::uint64_t ProjectSession::getFileRevisionGeneration() const
{
    return fileRevisionGeneration;
}

bool ProjectSession::hasSourceConflict(const Project::SourceId id, const std::string& contents) const
{
    const auto* saved = savedProject.getSource(id);
    const auto* current = project.getSource(id);
    if (saved == nullptr || current == nullptr || project.getSourceFile(id) != savedProject.getSourceFile(id))
        return true;
    return *current != *saved && *current != contents;
}

void ProjectSession::acceptSourceRevision(const Project::SourceId id, const std::string& contents)
{
    const auto* saved = savedProject.getSource(id);
    if (saved == nullptr)
        throw std::invalid_argument("Cannot reload a source absent from the saved project");
    if (project.getSource(id) == nullptr)
    {
        if (id == Project::SourceId::Common)
            project.common = savedProject.common;
        else if (id == Project::SourceId::CubeA)
            project.cubeA = savedProject.cubeA;
        else if (id == Project::SourceId::VolumeA)
            project.volumeA = savedProject.volumeA;
        else if (id == Project::SourceId::Sound)
            project.sound = savedProject.sound;
        else if (const auto index = Project::bufferIndex(id); index >= 0)
            project.buffers[index] = savedProject.buffers[index];
    }
    auto* current = project.getSource(id);
    auto* baseline = savedProject.getSource(id);
    assert(current != nullptr);
    assert(baseline != nullptr);
    *current = contents;
    *baseline = contents;
    project.getSourceFile(id) = savedProject.getSourceFile(id);
}

const std::filesystem::path& ProjectSession::getPath() const
{
    return path;
}

bool ProjectSession::isDirty() const
{
    return importedUnsaved || project != savedProject;
}

std::uint64_t ProjectSession::getVolumeGeneration() const
{
    return volumeGeneration;
}

const std::vector<Assets::ChannelAsset>& ProjectSession::getAssets() const
{
    return assets;
}

std::span<const Assets::ChannelAsset> ProjectSession::getCatalog() const
{
    return std::span(assets).first(catalogSize);
}

void ProjectSession::setAssetDimensions(const std::size_t index, std::optional<std::array<int, 3>> dimensions)
{
    assets.at(index).dimensions = dimensions;
}

static std::pair<Project::Project, std::vector<Assets::ChannelAsset>> loadCandidate(
    const std::filesystem::path& filePath,
    const std::filesystem::path& assetBase,
    const std::span<const Assets::ChannelAsset> catalog,
    std::vector<Project::FileRevision>* revisions = nullptr)
{
    auto warnings = std::vector<std::string> {};
    auto candidate = Project::loadProject(filePath, warnings, revisions);
    for (const auto& warning : warnings)
        std::cerr << warning << '\n';

    auto candidateAssets = std::vector<Assets::ChannelAsset>(catalog.begin(), catalog.end());
    const auto validateAndCollect = [&](const Project::ProjectPass& pass)
    {
        for (const auto& channel : pass.channels)
        {
            if (assetBase.empty() && !channel.assetPath.empty())
                throw std::runtime_error("Default project template cannot use document-relative asset paths: " +
                                         channel.assetPath);
            if (channel.source != Project::ChannelSource::Texture2D &&
                channel.source != Project::ChannelSource::Cubemap &&
                channel.source != Project::ChannelSource::Volume && channel.source != Project::ChannelSource::Video)
                continue;
            const auto asset = Assets::resolveChannelAsset(channel, catalog, assetBase);
            if (asset.isVideo)
            {
                if (!std::filesystem::is_regular_file(asset.path))
                    throw std::runtime_error("Video file not found: " + asset.path.string());
            }
            else static_cast<void>(Assets::decodeChannel(asset, channel.flipY));
            if (channel.assetPath.empty())
                continue;
            const auto found = std::ranges::find_if(candidateAssets,
                                                    [&](const Assets::ChannelAsset& item)
                                                    { return item.path == asset.path && item.kind == asset.kind && item.isVideo == asset.isVideo; });
            if (found == candidateAssets.end())
                candidateAssets.emplace_back(asset);
        }
    };
    validateAndCollect(candidate.image);
    for (const auto& pass : candidate.buffers)
        if (pass)
            validateAndCollect(*pass);
    if (candidate.cubeA)
        validateAndCollect(*candidate.cubeA);
    if (candidate.volumeA)
        validateAndCollect(*candidate.volumeA);
    if (candidate.sound)
        validateAndCollect(*candidate.sound);

    return { std::move(candidate), std::move(candidateAssets) };
}

void ProjectSession::replaceImported(Project::Project imported)
{
    project = std::move(imported);
    path.clear();
    fileRevisions.clear();
    ++fileRevisionGeneration;
    importedUnsaved = true;
    assets.resize(catalogSize);
}

void ProjectSession::create()
{
    const auto templatePath = resources / "default_project" / "default.json";
    try
    {
        auto [candidate, candidateAssets] = loadCandidate(templatePath, {}, getCatalog());
        auto candidateSaved = candidate;
        project = std::move(candidate);
        savedProject = std::move(candidateSaved);
        path.clear();
        fileRevisions.clear();
        ++fileRevisionGeneration;
        importedUnsaved = false;
        assets = std::move(candidateAssets);
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error("Cannot load default project template " + Project::pathUtf8(templatePath) + ": " +
                                 error.what());
    }
}

void ProjectSession::open(const std::filesystem::path& filePath)
{
    auto revisions = std::vector<Project::FileRevision> {};
    auto [candidate, candidateAssets] = loadCandidate(filePath, filePath, getCatalog(), &revisions);

    auto candidateSaved = candidate;
    auto candidatePath = filePath;
    project = std::move(candidate);
    savedProject = std::move(candidateSaved);
    path = std::move(candidatePath);
    fileRevisions = std::move(revisions);
    ++fileRevisionGeneration;
    importedUnsaved = false;
    assets = std::move(candidateAssets);
}

void ProjectSession::save(const std::filesystem::path& filePath)
{
    auto candidate = project;
    if (candidate.metadata.createdDate.empty())
        candidate.metadata.createdDate = currentLocalDate();
    const auto sameProject = !path.empty() &&
                             std::filesystem::weakly_canonical(filePath) == std::filesystem::weakly_canonical(path);
    if (!path.empty() && !sameProject)
    {
        Project::rebasePaths(candidate, path, filePath);
        prepareSaveAs(candidate, path, filePath);
    }
    auto candidateSaved = candidate;
    auto candidatePath = sameProject ? path : filePath;
    auto revisions = std::vector<Project::FileRevision> {};
    Project::saveProject(candidatePath, candidate, &revisions);
    project = std::move(candidate);
    path = std::move(candidatePath);
    savedProject = std::move(candidateSaved);
    fileRevisions = std::move(revisions);
    ++fileRevisionGeneration;
    importedUnsaved = false;
}

bool ProjectSession::updateChannel(const std::string_view pass, const int index, const ChannelPatch& patch)
{
    auto& current = getChannel(project, pass, index);
    auto candidate = makeChannelCandidate(project, current, patch);
    if (candidate == current)
        return false;
    if (patch.source && (candidate.source == Project::ChannelSource::Texture2D ||
        candidate.source == Project::ChannelSource::Cubemap || candidate.source == Project::ChannelSource::Volume ||
        candidate.source == Project::ChannelSource::Video))
    {
        if (!candidate.assetPath.empty() && Project::utf8Path(candidate.assetPath).is_absolute())
            throw std::runtime_error("Asset path must be relative to the project");
        const auto asset = Assets::resolveChannelAsset(candidate, getCatalog(), path);
        if (asset.isVideo)
        {
            if (!std::filesystem::is_regular_file(asset.path))
                throw std::runtime_error("Video file not found: " + asset.path.string());
        }
        else static_cast<void>(Assets::decodeChannel(asset, candidate.flipY));
        if (!candidate.assetPath.empty() && std::ranges::none_of(assets, [&](const auto& item)
            { return item.path == asset.path && item.kind == asset.kind && item.isVideo == asset.isVideo; }))
            assets.push_back(asset);
    }
    current = std::move(candidate);
    return true;
}

void ProjectSession::removePass(const std::string_view pass)
{
    App::removePass(project, pass);
    if (pass == "cubeA") ++cubeGeneration;
    else if (pass == "volumeA") ++volumeGeneration;
    else if (pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D')
        ++bufferGenerations[pass[6] - 'A'];
}

Render::ImageProject ProjectSession::prepareRenderProject(const PrepareVideo& prepareVideo) const
{
    auto rendered = Render::ImageProject {};
    rendered.bufferGenerations = bufferGenerations;
    rendered.cubeGeneration = cubeGeneration;
    rendered.volumeGeneration = volumeGeneration;
    if (project.common)
        rendered.common = *project.common;
    const auto populate = [&](Render::ImagePass& pass, const Project::ProjectPass& authored)
    {
        pass.source = authored.source;
        for (std::size_t i = 0; i < authored.channels.size(); ++i)
        {
            const auto& selection = authored.channels[i];
            auto& channel = pass.channels[i];
            if (selection.source == Project::ChannelSource::Texture2D ||
                selection.source == Project::ChannelSource::Cubemap ||
                selection.source == Project::ChannelSource::Volume)
            {
                const auto asset = Assets::resolveChannelAsset(selection, getCatalog(), path);
                channel = Assets::decodeChannel(asset, selection.flipY);
            }
            if (selection.source == Project::ChannelSource::Video)
            {
                if (!prepareVideo) throw std::runtime_error("Video playback is not available");
                prepareVideo(selection, channel);
            }
            if (selection.source == Project::ChannelSource::Keyboard)
                channel.keyboard = true;
            if (selection.source == Project::ChannelSource::Buffer)
                channel.buffer = selection.buffer;
            if (selection.source == Project::ChannelSource::CubeA)
                channel.cubeA = true;
            if (selection.source == Project::ChannelSource::VolumeA)
                channel.volumeA = true;
            channel.filter = static_cast<Render::ImageChannel::Filter>(selection.sampler.filter);
            channel.repeat = selection.sampler.repeat;
            channel.anisotropy = selection.sampler.anisotropy;
        }
    };
    populate(rendered.image, project.image);
    for (std::size_t i = 0; i < project.buffers.size(); ++i)
    {
        if (project.buffers[i])
        {
            rendered.buffers[i].emplace();
            populate(*rendered.buffers[i], *project.buffers[i]);
        }
    }
    if (project.cubeA)
    {
        rendered.cubeA.emplace();
        populate(*rendered.cubeA, *project.cubeA);
    }
    if (project.volumeA)
    {
        rendered.volumeA.emplace();
        populate(*rendered.volumeA, *project.volumeA);
    }
    if (project.sound)
    {
        rendered.sound.emplace();
        populate(*rendered.sound, *project.sound);
    }
    return rendered;
}

} // namespace Ftoy::App
