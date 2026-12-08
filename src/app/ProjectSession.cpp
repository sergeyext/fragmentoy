#include <algorithm>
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

#include "assets/ChannelAssets.hpp"
#include "project/ProjectFile.hpp"
#include "project/ProjectPaths.hpp"
#include "render/ImageInputs.hpp"

#include "ProjectSession.hpp"


namespace app
{
std::string loadDefaultCubeSource(const std::filesystem::path& resources)
{
    const auto path = resources / "default_project" / "cube-a.glsl";
    auto file = std::ifstream(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open default Cube A shader: " + path.string());
    auto source = std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad())
        throw std::runtime_error("Cannot read default Cube A shader: " + path.string());
    return source;
}

std::string loadDefaultBufferSource(const std::filesystem::path& resources)
{
    const auto path = resources / "default_project" / "default_buffer.glsl";
    auto file = std::ifstream(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open default Buffer shader: " + path.string());
    auto source = std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad())
        throw std::runtime_error("Cannot read default Buffer shader: " + path.string());
    return source;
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
    project::Project& candidate,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath)
{
    if (pathEntryExists(newPath))
        throw std::runtime_error("Save As destination already exists: " + newPath.string());
    const auto directory = newPath.parent_path() / (newPath.filename().native() +
                                                     std::filesystem::path(".sources").native());
    if (pathEntryExists(directory) && !std::filesystem::is_directory(directory))
        throw std::runtime_error("Save As shader directory is not a directory: " + directory.string());

    const auto defaults = project::Project {}.sourceFiles;
    const auto enabled = [&](const std::size_t index)
    {
        return index == 0 || (index == 1 ? candidate.common.has_value() :
            index == 6 ? candidate.cubeA.has_value() : index == 7 ? candidate.sound.has_value() :
            candidate.buffers[index - 2].has_value());
    };
    auto protectedPaths = std::set<std::filesystem::path> { std::filesystem::weakly_canonical(oldPath),
                                                            std::filesystem::weakly_canonical(newPath) };
    for (std::size_t i = 0; i < candidate.sourceFiles.size(); ++i)
        if (enabled(i))
            protectedPaths.insert(std::filesystem::weakly_canonical(oldPath.parent_path() /
                                                                    project::utf8Path(candidate.sourceFiles[i])));
    for (std::size_t i = 0; i < candidate.sourceFiles.size(); ++i)
    {
        const auto relative = std::filesystem::path(directory.filename()) / project::utf8Path(defaults[i]);
        candidate.sourceFiles[i] = project::pathUtf8(relative);
        if (!enabled(i))
            continue;
        const auto destination = newPath.parent_path() / relative;
        if (pathEntryExists(destination) ||
            !protectedPaths.insert(std::filesystem::weakly_canonical(destination)).second)
            throw std::runtime_error("Save As shader destination already exists or aliases a project file: " +
                                     destination.string());
    }
}

ProjectSession::ProjectSession(const std::filesystem::path& resources, const std::filesystem::path& initialPath)
    : resources(resources), assets(assets::channelAssets(resources))
{
    for (auto& asset : assets)
        asset.path = std::filesystem::weakly_canonical(asset.path);
    catalogSize = assets.size();
    if (initialPath.empty())
        create();
    else
        open(initialPath);
}

project::Project& ProjectSession::getProject()
{
    return project;
}

const project::Project& ProjectSession::getProject() const
{
    return project;
}

const std::filesystem::path& ProjectSession::getPath() const
{
    return path;
}

bool ProjectSession::isDirty() const
{
    return project != savedProject;
}

const std::vector<assets::ChannelAsset>& ProjectSession::getAssets() const
{
    return assets;
}

std::span<const assets::ChannelAsset> ProjectSession::getCatalog() const
{
    return std::span(assets).first(catalogSize);
}

void ProjectSession::setAssetDimensions(const std::size_t index, std::optional<std::array<int, 3>> dimensions)
{
    assets.at(index).dimensions = dimensions;
}

static std::pair<project::Project, std::vector<assets::ChannelAsset>> loadCandidate(
    const std::filesystem::path& filePath,
    const std::filesystem::path& assetBase,
    const std::span<const assets::ChannelAsset> catalog)
{
    auto warnings = std::vector<std::string> {};
    auto candidate = project::loadProject(filePath, warnings);
    for (const auto& warning : warnings)
        std::cerr << warning << '\n';

    auto candidateAssets = std::vector<assets::ChannelAsset>(catalog.begin(), catalog.end());
    const auto validateAndCollect = [&](const project::ProjectPass& pass)
    {
        for (const auto& channel : pass.channels)
        {
            if (assetBase.empty() && !channel.assetPath.empty())
                throw std::runtime_error("Default project template cannot use document-relative asset paths: " +
                                         channel.assetPath);
            if (channel.source != project::ChannelSource::Texture2D &&
                channel.source != project::ChannelSource::Cubemap &&
                channel.source != project::ChannelSource::Volume)
                continue;
            const auto asset = assets::resolveChannelAsset(channel, catalog, assetBase);
            static_cast<void>(assets::decodeChannel(asset, channel.flipY));
            if (channel.assetPath.empty())
                continue;
            const auto found = std::ranges::find_if(candidateAssets,
                                                    [&](const assets::ChannelAsset& item)
                                                    { return item.path == asset.path && item.kind == asset.kind; });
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
    if (candidate.sound)
        validateAndCollect(*candidate.sound);

    return { std::move(candidate), std::move(candidateAssets) };
}

void ProjectSession::create()
{
    const auto templatePath = resources / "default_project" / "default.fragmentoy.json";
    try
    {
        auto [candidate, candidateAssets] = loadCandidate(templatePath, {}, getCatalog());
        auto candidateSaved = candidate;
        project = std::move(candidate);
        savedProject = std::move(candidateSaved);
        path.clear();
        assets = std::move(candidateAssets);
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error("Cannot load default project template " + templatePath.string() + ": " +
                                 error.what());
    }
}

void ProjectSession::open(const std::filesystem::path& filePath)
{
    auto [candidate, candidateAssets] = loadCandidate(filePath, filePath, getCatalog());

    auto candidateSaved = candidate;
    auto candidatePath = filePath;
    project = std::move(candidate);
    savedProject = std::move(candidateSaved);
    path = std::move(candidatePath);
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
        project::rebasePaths(candidate, path, filePath);
        prepareSaveAs(candidate, path, filePath);
    }
    auto candidateSaved = candidate;
    auto candidatePath = sameProject ? path : filePath;
    project::saveProject(candidatePath, candidate);
    project = std::move(candidate);
    path = std::move(candidatePath);
    savedProject = std::move(candidateSaved);
}

bool ProjectSession::updateChannel(const std::string_view pass, const int index, const ChannelPatch& patch)
{
    auto& current = getChannel(project, pass, index);
    auto candidate = makeChannelCandidate(project, current, patch);
    if (candidate == current)
        return false;
    if (patch.source && (candidate.source == project::ChannelSource::Texture2D ||
        candidate.source == project::ChannelSource::Cubemap || candidate.source == project::ChannelSource::Volume))
    {
        if (!candidate.assetPath.empty() && project::utf8Path(candidate.assetPath).is_absolute())
            throw std::runtime_error("Asset path must be relative to the project");
        const auto asset = assets::resolveChannelAsset(candidate, getCatalog(), path);
        static_cast<void>(assets::decodeChannel(asset, candidate.flipY));
        if (!candidate.assetPath.empty() && std::ranges::none_of(assets, [&](const auto& item)
            { return item.path == asset.path && item.kind == asset.kind; }))
            assets.push_back(asset);
    }
    current = std::move(candidate);
    return true;
}

void ProjectSession::removePass(const std::string_view pass)
{
    app::removePass(project, pass);
    if (pass == "cubeA") ++cubeGeneration;
    else if (pass.size() == 7 && pass.substr(0, 6) == "buffer" && pass[6] >= 'A' && pass[6] <= 'D')
        ++bufferGenerations[pass[6] - 'A'];
}

render::ImageProject ProjectSession::prepareRenderProject() const
{
    auto rendered = render::ImageProject {};
    rendered.bufferGenerations = bufferGenerations;
    rendered.cubeGeneration = cubeGeneration;
    if (project.common)
        rendered.common = *project.common;
    const auto populate = [&](render::ImagePass& pass, const project::ProjectPass& authored)
    {
        pass.source = authored.source;
        for (std::size_t i = 0; i < authored.channels.size(); ++i)
        {
            const auto& selection = authored.channels[i];
            auto& channel = pass.channels[i];
            if (selection.source == project::ChannelSource::Texture2D ||
                selection.source == project::ChannelSource::Cubemap ||
                selection.source == project::ChannelSource::Volume)
            {
                const auto asset = assets::resolveChannelAsset(selection, getCatalog(), path);
                channel = assets::decodeChannel(asset, selection.flipY);
            }
            if (selection.source == project::ChannelSource::Keyboard)
                channel.keyboard = true;
            if (selection.source == project::ChannelSource::Buffer)
                channel.buffer = selection.buffer;
            if (selection.source == project::ChannelSource::CubeA)
                channel.cubeA = true;
            channel.filter = static_cast<render::ImageChannel::Filter>(selection.sampler.filter);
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
    if (project.sound)
    {
        rendered.sound.emplace();
        populate(*rendered.sound, *project.sound);
    }
    return rendered;
}

} // namespace app
