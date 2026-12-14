#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Assets/ChannelAssets.hpp"
#include "Project/Project.hpp"
#include "Project/FileRevision.hpp"
#include "Render/ImageInputs.hpp"
#include "App/ProjectOperations.hpp"


namespace Ftoy::App
{
class ProjectSession
{
public:
    explicit ProjectSession(const std::filesystem::path& resources, const std::filesystem::path& initialPath = {});

    Project::Project& getProject();
    [[nodiscard]] const Project::Project& getProject() const;
    [[nodiscard]] const Project::Project& getSavedProject() const;
    [[nodiscard]] const std::vector<Project::FileRevision>& getFileRevisions() const;
    [[nodiscard]] std::uint64_t getFileRevisionGeneration() const;
    [[nodiscard]] bool hasSourceConflict(Project::SourceId id, const std::string& contents) const;
    void acceptSourceRevision(Project::SourceId id, const std::string& contents);
    [[nodiscard]] const std::filesystem::path& getPath() const;
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] std::uint64_t getVolumeGeneration() const;
    [[nodiscard]] const std::vector<Assets::ChannelAsset>& getAssets() const;
    [[nodiscard]] std::span<const Assets::ChannelAsset> getCatalog() const;
    void setAssetDimensions(std::size_t index, std::optional<std::array<int, 3>> dimensions);

    void replaceImported(Project::Project imported);
    void create();
    void open(const std::filesystem::path& filePath);
    void save(const std::filesystem::path& filePath);
    bool updateChannel(std::string_view pass, int index, const ChannelPatch& patch);
    void removePass(std::string_view pass);
    using PrepareVideo = std::function<void(const Project::ProjectChannel&, Render::ImageChannel&)>;
    [[nodiscard]] Render::ImageProject prepareRenderProject(const PrepareVideo& prepareVideo = {}) const;

private:
    Project::Project project;
    Project::Project savedProject;
    std::vector<Project::FileRevision> fileRevisions;
    std::uint64_t fileRevisionGeneration = 0;
    std::filesystem::path resources;
    std::filesystem::path path;
    bool importedUnsaved = false;
    std::vector<Assets::ChannelAsset> assets;
    std::size_t catalogSize = 0;
    std::array<std::uint64_t, 4> bufferGenerations {};
    std::uint64_t cubeGeneration = 0;
    std::uint64_t volumeGeneration = 0;
};

std::string loadDefaultBufferSource(const std::filesystem::path& resources);
std::string loadDefaultCubeSource(const std::filesystem::path& resources);
std::string loadDefaultVolumeSource(const std::filesystem::path& resources);
std::string loadDefaultSoundSource(const std::filesystem::path& resources);

} // namespace Ftoy::App
