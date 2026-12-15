#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Audio/AudioConfig.hpp"

#include "Render/FrameTimeAverage.hpp"
#include "Render/ImageInputs.hpp"
#include "Render/ProgramBinary.hpp"
#include "Render/ShaderDiagnostic.hpp"
#include "Render/ShaderPreparationWorker.hpp"
#include "Render/UniformLocations.hpp"


namespace Ftoy::Render
{

enum class CaptureTarget { Image, BufferA, BufferB, BufferC, BufferD };

struct CapturedImage
{
    int width = 0, height = 0;
    // Tightly packed RGBA8, opaque alpha, top row first.
    std::vector<unsigned char> pixels;
};

struct SoundBlock
{
    std::uint64_t firstSample = 0, generation = 0;
    int frameCount = Audio::framesPerBlock;
    std::array<float, Audio::framesPerBlock * Audio::channelCount> samples {};
};

class ImageRenderer
{
public:
    explicit ImageRenderer(ShaderPreparationWorker::Prepare prepare = prepareShader);
    ~ImageRenderer();
    ImageRenderer(const ImageRenderer&) = delete;
    ImageRenderer& operator=(const ImageRenderer&) = delete;
    bool compile(const ImageProject& project, std::string& error, std::vector<ShaderDiagnostic>* diagnostics = nullptr);
    bool compile(
        const std::string& source,
        const std::array<ImageChannel, 4>& channels,
        std::string& error,
        std::vector<ShaderDiagnostic>* diagnostics = nullptr);
    [[nodiscard]] bool getSpirvSupported() const;
    [[nodiscard]] bool getSpirvEnabled() const;
    bool setSpirvEnabled(bool enabled);
    [[nodiscard]] SpirvOptimization getSpirvOptimization() const;
    bool setSpirvOptimization(SpirvOptimization optimization);
    [[nodiscard]] bool getSpirvDontInline() const;
    bool setSpirvDontInline(bool enabled);
    [[nodiscard]] bool getSpirvDontUnroll() const;
    bool setSpirvDontUnroll(bool enabled);
    [[nodiscard]] static bool isSpirvCapabilityUsable(
        bool core46, bool arb, bool shaderBinary, bool coreSpecialize, bool arbSpecialize, bool advertisedFormat);
    std::uint64_t submitPreparation(const ImageProject& project);
    void invalidatePreparation();
    std::optional<ShaderPreparationResult> pollPreparation();
    std::optional<ShaderPreparationResult> waitPreparation(
        std::uint64_t generation, std::chrono::milliseconds timeout);
    std::optional<ShaderPreparationResult> waitPreparation(std::uint64_t generation);
    bool publishPrepared(const ImageProject& project, const ShaderPreparationResult& prepared, std::string& error,
        std::vector<ShaderDiagnostic>* diagnostics = nullptr, double* driverDuration = nullptr,
        bool* shaderFailure = nullptr, std::vector<ProgramBinary>* binaries = nullptr,
        bool saveSuccessfulBinaries = false);
    bool render(int width, int height, const ImageFrame& frame, bool advance = true,
        const std::function<void()>& soundService = {});
    bool uploadVideoFrame(std::uint64_t id, std::span<const std::uint8_t> rgba, double pts, std::string& error);
    [[nodiscard]] bool hasVideo(std::uint64_t id) const;
    void restart();
    bool submitSound(std::uint64_t firstSample, const ImageFrame& frame, std::string& error);
    bool pollSound(SoundBlock& block, std::string& error);
    void resetSound();
    [[nodiscard]] std::size_t getSoundOccupiedSlots() const;
    [[nodiscard]] std::size_t getSoundUsableSlots() const;
    // Sizes of published programs in preparation order; zero means unavailable.
    [[nodiscard]] std::vector<std::size_t> getInternalBinarySizes() const;
    [[nodiscard]] std::optional<double> getGpuFrameTimeMs() const;
    [[nodiscard]] unsigned getTexture() const;
    [[nodiscard]] unsigned getBufferTexture(int index) const;
    bool capture(CaptureTarget target, double scale, CapturedImage& result, std::string& error);

private:
    struct Pass
    {
        Pass() = default;
        ~Pass();
        Pass(const Pass&) = delete;
        Pass& operator=(const Pass&) = delete;
        Pass(Pass&& other) noexcept;
        Pass& operator=(Pass&& other) noexcept;
        unsigned program = 0;
        std::array<unsigned, 4> textures{}, samplers{};
        std::array<unsigned, 4> targets{};
        std::array<bool, 4> mipmaps{}, keyboards{}, cubes{}, volumes{};
        std::array<std::uint64_t, 4> videos{};
        std::array<bool, 4> videoFlipY{};
        std::array<bool, UniformLocations::Count> activeUniforms{};
        std::array<int, 4> widths{}, heights{}, depths{}, buffers{{-1, -1, -1, -1}};
        void release();
    };

    struct Buffer
    {
        std::array<unsigned, 2> textures{};
        int current = 0;
        std::array<bool, 2> mipDirty{{true, true}};
    };

    static bool compilePass(
        const ImagePass& pass,
        const PreparedShader& prepared,
        const std::string& name,
        unsigned vertexShader,
        Pass& result,
        std::string& error,
        std::vector<ShaderDiagnostic>* diagnostics,
        double& driverDuration,
        bool& shaderFailure);

    bool createBuffer(int width, int height, Buffer& buffer) const;
    bool createCube(Buffer& cube) const;
    bool createVolume(Buffer& volume) const;
    bool resize(int width, int height);
    void clearBuffers();
    void pollGpuFrameTimes();
    void resetGpuFrameTimes();
    void drawPass(const Pass& pass, unsigned target, const ImageFrame& frame, int face = -1,
        unsigned soundFramebuffer = 0, int firstSample = 0, int layer = -1);
    struct SoundSlot
    {
        unsigned texture = 0, framebuffer = 0, buffer = 0;
        void* fence = nullptr;
        std::uint64_t firstSample = 0, generation = 0;
        bool unusable = false;
    };
    std::array<SoundSlot, Audio::readbackSlotCount> soundSlots {};
    std::deque<std::size_t> soundPending;
    std::uint64_t soundGeneration = 0;
    ShaderPreparationWorker shaderWorker;
    std::uint64_t shaderGeneration = 0;
    bool spirvSupported = false;
    bool spirvEnabled = false;
    SpirvOptimization spirvOptimization = SpirvOptimization::Conservative;
    bool spirvDontInline = false;
    bool spirvDontUnroll = false;
    std::array<Pass, 8> passes{};
    struct VideoTexture;
    std::map<std::uint64_t, std::shared_ptr<VideoTexture>> videos;
    std::array<Buffer, 4> buffers{};
    Buffer cube;
    Buffer volume;
    std::array<std::uint64_t, 4> bufferGenerations{};
    std::uint64_t cubeGeneration = 0;
    std::uint64_t volumeGeneration = 0;
    unsigned vao = 0, framebuffer = 0, imageOutput = 0, fallback = 0, keyboardTexture = 0;
    unsigned captureReadFramebuffer = 0, captureDrawFramebuffer = 0, captureTexture = 0;
    int captureWidth = 0, captureHeight = 0;
    std::array<bool, 5> captureValid{};
    int targetWidth = 0, targetHeight = 0;
    bool resetPending = false, imageDirty = true;
    std::array<unsigned, 8> frameQueries{};
    std::size_t nextFrameQuery = 0, pendingFrameQueries = 0, discardedFrameQueries = 0;
    FrameTimeAverage gpuFrameTime;
};

} // namespace Ftoy::Render
