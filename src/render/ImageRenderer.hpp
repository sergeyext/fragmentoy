#pragma once

#include <array>
#include <string>
#include <vector>

#include "render/ImageInputs.hpp"
#include "render/ShaderDiagnostic.hpp"


namespace render
{

class ImageRenderer
{
public:
    ImageRenderer();
    ~ImageRenderer();
    ImageRenderer(const ImageRenderer&) = delete;
    ImageRenderer& operator=(const ImageRenderer&) = delete;
    bool compile(const ImageProject& project, std::string& error, std::vector<ShaderDiagnostic>* diagnostics = nullptr);
    bool compile(
        const std::string& source,
        const std::array<ImageChannel, 4>& channels,
        std::string& error,
        std::vector<ShaderDiagnostic>* diagnostics = nullptr);
    bool render(int width, int height, const ImageFrame& frame, bool advance = true);
    void restart();
    [[nodiscard]] unsigned getTexture() const;
    [[nodiscard]] unsigned getBufferTexture(int index) const;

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
        std::array<bool, 4> mipmaps{}, keyboards{};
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
        const std::string& common,
        const ImagePass& pass,
        const std::string& name,
        unsigned vertexShader,
        Pass& result,
        std::string& error,
        ShaderSource passSource,
        std::vector<ShaderDiagnostic>* diagnostics);

    bool createBuffer(int width, int height, Buffer& buffer) const;
    bool resize(int width, int height);
    void clearBuffers();
    void drawPass(const Pass& pass, unsigned target, const ImageFrame& frame);
    std::array<Pass, 5> passes{};
    std::array<Buffer, 4> buffers{};
    unsigned vao = 0, framebuffer = 0, imageOutput = 0, fallback = 0, keyboardTexture = 0;
    int targetWidth = 0, targetHeight = 0;
    bool resetPending = false, imageDirty = true;
};

} // namespace render
