#include <algorithm>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "assets/ChannelAssets.hpp"
#include "project/ProjectFile.hpp"
#include "project/ProjectPaths.hpp"
#include "render/ImageInputs.hpp"

#include "ProjectSession.hpp"


namespace app
{
static constexpr std::string_view defaultShader = R"(void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    // Normalized pixel coordinates (from 0 to 1)
    vec2 uv = fragCoord/iResolution.xy;

    // Time varying pixel color
    vec3 col = 0.5 + 0.5*cos(iTime+uv.xyx+vec3(0,2,4));

    // Output to screen
    fragColor = vec4(col,1.0);
}
)";

std::string_view defaultBufferSource()
{
    return R"(void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
    fragColor = vec4(fragCoord / iResolution.xy, 0.0, 1.0);
}
)";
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

ProjectSession::ProjectSession(const std::filesystem::path& resources) : assets(assets::channelAssets(resources))
{
    for (auto& asset : assets)
        asset.path = std::filesystem::weakly_canonical(asset.path);
    catalogSize = assets.size();
    create();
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

void ProjectSession::setAssetDimensions(const std::size_t index, std::optional<std::array<int, 2>> dimensions)
{
    assets.at(index).dimensions = dimensions;
}

void ProjectSession::create()
{
    auto candidate = project::Project {};
    candidate.image.source = defaultShader;
    auto candidateSaved = candidate;
    project = std::move(candidate);
    savedProject = std::move(candidateSaved);
    path.clear();
    assets.resize(catalogSize);
}

void ProjectSession::open(const std::filesystem::path& filePath)
{
    auto warnings = std::vector<std::string> {};
    auto candidate = project::loadProject(filePath, warnings);
    for (const auto& warning : warnings)
        std::cerr << warning << '\n';

    auto candidateAssets = std::vector<assets::ChannelAsset>(getCatalog().begin(), getCatalog().end());
    const auto validateAndCollect = [&](const project::ProjectPass& pass)
    {
        for (const auto& channel : pass.channels)
        {
            if (channel.source != project::ChannelSource::Texture2D &&
                channel.source != project::ChannelSource::Cubemap)
                continue;
            const auto asset = assets::resolveChannelAsset(channel, getCatalog(), filePath);
            static_cast<void>(assets::decodeChannel(asset, channel.sampler.flipY));
            if (channel.assetPath.empty())
                continue;
            const auto found = std::ranges::find_if(candidateAssets,
                                                    [&](const assets::ChannelAsset& item)
                                                    { return item.path == asset.path && item.cube == asset.cube; });
            if (found == candidateAssets.end())
                candidateAssets.emplace_back(asset);
        }
    };
    validateAndCollect(candidate.image);
    for (const auto& pass : candidate.buffers)
        if (pass)
            validateAndCollect(*pass);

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
    if (!path.empty() && filePath != path)
        project::rebasePaths(candidate, path, filePath);
    auto candidateSaved = candidate;
    auto candidatePath = filePath;
    project::saveProject(filePath, candidate);
    project = std::move(candidate);
    path = std::move(candidatePath);
    savedProject = std::move(candidateSaved);
}

render::ImageProject ProjectSession::prepareRenderProject() const
{
    auto rendered = render::ImageProject {};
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
                selection.source == project::ChannelSource::Cubemap)
            {
                const auto asset = assets::resolveChannelAsset(selection, getCatalog(), path);
                channel = assets::decodeChannel(asset, selection.sampler.flipY);
            }
            if (selection.source == project::ChannelSource::Keyboard)
                channel.keyboard = true;
            if (selection.source == project::ChannelSource::Buffer)
                channel.buffer = selection.buffer;
            channel.filter = static_cast<render::ImageChannel::Filter>(selection.sampler.filter);
            channel.repeat = selection.sampler.repeat;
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
    return rendered;
}

} // namespace app
