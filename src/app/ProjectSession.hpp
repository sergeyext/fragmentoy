#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "assets/ChannelAssets.hpp"
#include "project/Project.hpp"
#include "render/ImageInputs.hpp"
#include "app/ProjectOperations.hpp"


namespace app
{
class ProjectSession
{
public:
    explicit ProjectSession(const std::filesystem::path& resources, const std::filesystem::path& initialPath = {});

    project::Project& getProject();
    [[nodiscard]] const project::Project& getProject() const;
    [[nodiscard]] const std::filesystem::path& getPath() const;
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] const std::vector<assets::ChannelAsset>& getAssets() const;
    [[nodiscard]] std::span<const assets::ChannelAsset> getCatalog() const;
    void setAssetDimensions(std::size_t index, std::optional<std::array<int, 3>> dimensions);

    void create();
    void open(const std::filesystem::path& filePath);
    void save(const std::filesystem::path& filePath);
    bool updateChannel(std::string_view pass, int index, const ChannelPatch& patch);
    void removePass(std::string_view pass);
    [[nodiscard]] render::ImageProject prepareRenderProject() const;

private:
    project::Project project;
    project::Project savedProject;
    std::filesystem::path resources;
    std::filesystem::path path;
    std::vector<assets::ChannelAsset> assets;
    std::size_t catalogSize = 0;
    std::array<std::uint64_t, 4> bufferGenerations {};
    std::uint64_t cubeGeneration = 0;
};

std::string loadDefaultBufferSource(const std::filesystem::path& resources);
std::string loadDefaultCubeSource(const std::filesystem::path& resources);
std::string loadDefaultSoundSource(const std::filesystem::path& resources);

} // namespace app
