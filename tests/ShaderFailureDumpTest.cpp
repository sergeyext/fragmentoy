#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <gtest/gtest.h>

#include "App/ShaderFailureDump.hpp"


namespace
{
std::string readFile(const std::filesystem::path& path)
{
    auto stream = std::ifstream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
}

TEST(ShaderFailureDumpTest, WritesAvailableRepresentationsAndDoesNotOverwrite)
{
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-dump-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    Ftoy::Render::ImageProject project;
    project.buffers[0].emplace();
    project.cubeA.emplace();
    project.sound.emplace();
    project.volumeA.emplace();
    Ftoy::Render::ShaderPreparationResult prepared;
    prepared.vertex.source = "vertex";
    prepared.shaders.resize(5);
    prepared.shaders[0].angleSource = "angle buffer";
    prepared.shaders[0].source = "buffer";
    prepared.shaders[0].rawSpirv = {0x07230203, 42};
    prepared.shaders[0].rawDisassembly = "raw assembly";
    prepared.shaders[0].spirv = {0x07230203, 99};
    prepared.shaders[0].optimizedDisassembly = "optimized assembly";
    prepared.shaders[1].source = "partial image";
    prepared.shaders[2].source = "cube";
    prepared.shaders[3].source = "sound";
    prepared.shaders[4].source = "volume";
    std::vector<Ftoy::Render::ProgramBinary> binaries(5);
    binaries[1] = {123456u, {0, 0xff, 0x41}};
    binaries[4] = {42, {0x42, 0}};
    std::string diagnostic = "Buffer A: failed";
    Ftoy::App::dumpShaderIntermediates(root / "project.json", project, prepared, diagnostic, false, binaries);
    ASSERT_TRUE(std::filesystem::is_directory(root / "output"));
    const auto first = std::filesystem::directory_iterator(root / "output")->path();
    EXPECT_EQ(readFile(first / "diagnostics.txt"), "Buffer A: failed");
    EXPECT_EQ(readFile(first / "Vertex.glsl"), "vertex");
    EXPECT_EQ(readFile(first / "BufferA.angle.glsl"), "angle buffer");
    EXPECT_EQ(readFile(first / "BufferA.raw.spvasm"), "raw assembly");
    EXPECT_EQ(readFile(first / "BufferA.optimized.spvasm"), "optimized assembly");
    EXPECT_EQ(readFile(first / "BufferA.optimized.spv"),
        std::string(reinterpret_cast<const char*>(prepared.shaders[0].spirv.data()),
            prepared.shaders[0].spirv.size() * sizeof(std::uint32_t)));
    EXPECT_EQ(readFile(first / "Image.glsl"), "partial image");
    EXPECT_EQ(readFile(first / "CubeA.glsl"), "cube");
    EXPECT_EQ(readFile(first / "Sound.glsl"), "sound");
    EXPECT_EQ(readFile(first / "VolumeA.glsl"), "volume");
    EXPECT_FALSE(std::filesystem::exists(first / "Image.raw.spv"));
    EXPECT_FALSE(std::filesystem::exists(first / "Image.optimized.spv"));
    EXPECT_FALSE(std::filesystem::exists(first / "Image.optimized.spvasm"));
    EXPECT_FALSE(std::filesystem::exists(first / "Vertex.internal.bin"));
    EXPECT_FALSE(std::filesystem::exists(first / "BufferA.internal.bin"));
    EXPECT_FALSE(std::filesystem::exists(first / "BufferA.internal.format.txt"));
    EXPECT_EQ(readFile(first / "Image.internal.bin"), std::string("\0\xff\x41", 3));
    EXPECT_EQ(readFile(first / "Image.internal.format.txt"), "123456\n");
    EXPECT_EQ(readFile(first / "VolumeA.internal.bin"), std::string("B\0", 2));
    EXPECT_EQ(readFile(first / "VolumeA.internal.format.txt"), "42\n");
    const auto bytes = readFile(first / "BufferA.raw.spv");
    EXPECT_EQ(bytes, std::string(reinterpret_cast<const char*>(prepared.shaders[0].rawSpirv.data()),
        prepared.shaders[0].rawSpirv.size() * sizeof(std::uint32_t)));
    diagnostic = "second failure";
    Ftoy::App::dumpShaderIntermediates(root / "project.json", project, prepared, diagnostic, false);
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(root / "output"),
        std::filesystem::directory_iterator()), 2);
    EXPECT_EQ(readFile(first / "diagnostics.txt"), "Buffer A: failed");
    std::string notice;
    Ftoy::App::dumpShaderIntermediates(root / "project.json", project, prepared, notice, true, binaries);
    EXPECT_NE(notice.find("Shader intermediates written to "), std::string::npos);
    std::size_t successes = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root / "output"))
    {
        if (!entry.path().filename().string().starts_with("success-"))
            continue;
        ++successes;
        EXPECT_EQ(readFile(entry.path() / "diagnostics.txt"), "Compilation succeeded");
        EXPECT_EQ(readFile(entry.path() / "BufferA.raw.spv"), bytes);
        EXPECT_EQ(readFile(entry.path() / "Vertex.glsl"), "vertex");
        EXPECT_EQ(readFile(entry.path() / "Image.internal.bin"), std::string("\0\xff\x41", 3));
        EXPECT_EQ(readFile(entry.path() / "Image.internal.format.txt"), "123456\n");
    }
    EXPECT_EQ(successes, 1u);
    std::filesystem::remove_all(root);
}

TEST(ShaderFailureDumpTest, UnsavedAndFilesystemFailurePreserveDiagnostic)
{
    Ftoy::Render::ImageProject project;
    Ftoy::Render::ShaderPreparationResult prepared;
    std::string diagnostic = "original";
    Ftoy::App::dumpShaderIntermediates({}, project, prepared, diagnostic, false);
    EXPECT_EQ(diagnostic, "original");
    const auto root = std::filesystem::temp_directory_path() / ("fragmentoy-dump-blocked-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    std::ofstream(root / "output") << "not a directory";
    Ftoy::App::dumpShaderIntermediates(root / "project.json", project, prepared, diagnostic, false);
    EXPECT_TRUE(diagnostic.starts_with("original\nCannot write shader intermediates:"));
    std::filesystem::remove_all(root);
}
