#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

#include <GL/glew.h>

#include "Render/FullscreenVertexShader.hpp"
#include "Render/ShaderPreparation.hpp"
#include "Render/UniformLocations.hpp"
#include "Video/VideoConfig.hpp"
#include "ImageRenderer.hpp"


namespace Ftoy::Render
{

static constexpr int CubeSize = 1024;
static constexpr int VolumeSize = 128;
static constexpr int ImagePassIndex = 4;
static constexpr int CubePassIndex = 5;
static constexpr int SoundPassIndex = 6;
static constexpr int VolumePassIndex = 7;
static constexpr int PassCount = 8;

struct ImageRenderer::VideoTexture
{
    int width = 0;
    int height = 0;
    int layer = -1;
    double pts = 0;
    std::array<unsigned, 2> arrays {};
    std::array<std::array<unsigned, Video::videoQueueCapacity>, 2> views {};
    std::vector<std::uint8_t> flipped;

    ~VideoTexture()
    {
        for (auto& variant : views)
            glDeleteTextures(static_cast<GLsizei>(variant.size()), variant.data());
        glDeleteTextures(static_cast<GLsizei>(arrays.size()), arrays.data());
    }

    bool create(int videoWidth, int videoHeight, std::string& error);
    bool upload(std::span<const std::uint8_t> rgba, double presentationTime, std::string& error);
};

bool ImageRenderer::VideoTexture::create(const int videoWidth, const int videoHeight, std::string& error)
{
    if (videoWidth <= 0 || videoHeight <= 0 ||
        static_cast<std::size_t>(videoWidth) > std::numeric_limits<std::size_t>::max() / 4 /
            static_cast<std::size_t>(videoHeight))
    {
        error = "Invalid video dimensions";
        return false;
    }
    width = videoWidth;
    height = videoHeight;
    flipped.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    auto levels = 1;
    for (auto dimension = std::max(width, height); dimension > 1; dimension /= 2) ++levels;
    GLint previousArray = 0, previous2d = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &previousArray);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous2d);
    glGenTextures(static_cast<GLsizei>(arrays.size()), arrays.data());
    for (std::size_t variant = 0; variant < arrays.size(); ++variant)
    {
        glBindTexture(GL_TEXTURE_2D_ARRAY, arrays[variant]);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, levels, GL_RGBA8, width, height,
            static_cast<GLsizei>(Video::videoQueueCapacity));
        glGenTextures(static_cast<GLsizei>(views[variant].size()), views[variant].data());
        for (std::size_t i = 0; i < views[variant].size(); ++i)
        {
            glTextureView(views[variant][i], GL_TEXTURE_2D, arrays[variant], GL_RGBA8, 0,
                static_cast<GLuint>(levels), static_cast<GLuint>(i), 1);
            glBindTexture(GL_TEXTURE_2D, views[variant][i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
        }
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, static_cast<GLuint>(previousArray));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous2d));
    if (glGetError() != GL_NO_ERROR)
    {
        error = "Cannot allocate video texture storage";
        return false;
    }
    return true;
}

bool ImageRenderer::VideoTexture::upload(const std::span<const std::uint8_t> rgba,
    const double presentationTime, std::string& error)
{
    if (rgba.size() != flipped.size() || !std::isfinite(presentationTime) || presentationTime < 0)
    {
        error = "Invalid video frame";
        return false;
    }
    const auto rowBytes = static_cast<std::size_t>(width) * 4;
    for (int row = 0; row < height; ++row)
        std::memcpy(flipped.data() + static_cast<std::size_t>(row) * rowBytes,
            rgba.data() + static_cast<std::size_t>(height - 1 - row) * rowBytes, rowBytes);
    GLint unpackBuffer = 0, alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0;
    GLint imageHeight = 0, skipImages = 0, swapBytes = 0, previousArray = 0, previous2d = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
    glGetIntegerv(GL_UNPACK_IMAGE_HEIGHT, &imageHeight);
    glGetIntegerv(GL_UNPACK_SKIP_IMAGES, &skipImages);
    glGetIntegerv(GL_UNPACK_SWAP_BYTES, &swapBytes);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &previousArray);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous2d);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    const auto next = (layer + 1) % static_cast<int>(Video::videoQueueCapacity);
    for (std::size_t variant = 0; variant < arrays.size(); ++variant)
    {
        glBindTexture(GL_TEXTURE_2D_ARRAY, arrays[variant]);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, next, width, height, 1, GL_RGBA, GL_UNSIGNED_BYTE,
            variant == 0 ? rgba.data() : flipped.data());
        glBindTexture(GL_TEXTURE_2D, views[variant][static_cast<std::size_t>(next)]);
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, imageHeight);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, skipImages);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, swapBytes);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
    glBindTexture(GL_TEXTURE_2D_ARRAY, static_cast<GLuint>(previousArray));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous2d));
    if (glGetError() != GL_NO_ERROR)
    {
        error = "Cannot upload video frame";
        return false;
    }
    layer = next;
    pts = presentationTime;
    return true;
}

struct ChannelType
{
    const char* sampler;
    GLenum uniform;
    GLenum target;
};

static ChannelType channelType(const ImageChannel& channel)
{
    if (channel.cubeA)
        return { "samplerCube", GL_SAMPLER_CUBE, GL_TEXTURE_CUBE_MAP };
    if (channel.volumeA)
        return { "sampler3D", GL_SAMPLER_3D, GL_TEXTURE_3D };
    if (channel.buffer < 0 && !channel.keyboard && channel.width != 0)
    {
        switch (channel.kind)
        {
        case StaticMediaKind::Cubemap:
            return {
                "samplerCube",
                GL_SAMPLER_CUBE,
                GL_TEXTURE_CUBE_MAP
            };
        case StaticMediaKind::Volume:
            return {
                "sampler3D",
                GL_SAMPLER_3D,
                GL_TEXTURE_3D
            };
        default:
            break;
        }
    }
    return {
        "sampler2D",
        GL_SAMPLER_2D,
        GL_TEXTURE_2D
    };
}

static unsigned shader(unsigned type, const std::string& source, std::string& error)
{
    unsigned s = glCreateShader(type);
    const char* text = source.c_str();
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    int ok = 0, length = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &length);
        std::string log(std::max(length, 1), '\0');
        int written = 0;
        glGetShaderInfoLog(s, length, &written, log.data());
        log.resize(static_cast<std::size_t>(written));
        error = log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}


static unsigned spirvShader(const unsigned type, const std::vector<std::uint32_t>& words, std::string& error)
{
    if (words.empty() ||
        words.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) / sizeof(words[0]))
    {
        error = "Invalid SPIR-V module size";
        return 0;
    }
    const auto shaderId = glCreateShader(type);
    if (!shaderId)
    {
        error = "Cannot create shader";
        return 0;
    }
    if (const auto code = glGetError(); code != GL_NO_ERROR)
    {
        error = "OpenGL error before loading SPIR-V binary: " + std::to_string(code);
        glDeleteShader(shaderId);
        return 0;
    }
    glShaderBinary(1, &shaderId, GL_SHADER_BINARY_FORMAT_SPIR_V, words.data(),
        static_cast<GLsizei>(words.size() * sizeof(words[0])));
    if (const auto code = glGetError(); code != GL_NO_ERROR)
    {
        error = "Cannot load SPIR-V binary (OpenGL error " + std::to_string(code) + ")";
        glDeleteShader(shaderId);
        return 0;
    }
    if (GLEW_VERSION_4_6 && glSpecializeShader != nullptr)
        glSpecializeShader(shaderId, "main", 0, nullptr, nullptr);
    else
        glSpecializeShaderARB(shaderId, "main", 0, nullptr, nullptr);
    if (const auto code = glGetError(); code != GL_NO_ERROR)
    {
        error = "Cannot specialize SPIR-V shader (OpenGL error " + std::to_string(code) + ")";
        glDeleteShader(shaderId);
        return 0;
    }
    auto success = 0;
    glGetShaderiv(shaderId, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        auto length = 0;
        glGetShaderiv(shaderId, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        auto written = 0;
        glGetShaderInfoLog(shaderId, length, &written, log.data());
        log.resize(static_cast<std::size_t>(written));
        error = log.empty() ? "SPIR-V specialization failed without a diagnostic" : std::move(log);
        glDeleteShader(shaderId);
        return 0;
    }
    return shaderId;
}

static bool isSamplerType(const GLenum type)
{
    switch (type)
    {
    case GL_SAMPLER_2D:
    case GL_SAMPLER_3D:
    case GL_SAMPLER_CUBE:
    case GL_SAMPLER_2D_SHADOW:
    case GL_SAMPLER_2D_ARRAY:
    case GL_SAMPLER_2D_ARRAY_SHADOW:
    case GL_SAMPLER_CUBE_SHADOW:
    case GL_INT_SAMPLER_2D:
    case GL_INT_SAMPLER_3D:
    case GL_INT_SAMPLER_CUBE:
    case GL_INT_SAMPLER_2D_ARRAY:
    case GL_UNSIGNED_INT_SAMPLER_2D:
    case GL_UNSIGNED_INT_SAMPLER_3D:
    case GL_UNSIGNED_INT_SAMPLER_CUBE:
    case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
        return true;
    default:
        return false;
    }
}

static bool sameUniformName(const std::string& reflected, const std::string& mapped)
{
    return reflected == mapped || reflected == mapped + "[0]";
}

static bool validateSpirvUniforms(const GLuint program, const PreparedShader& prepared,
    const std::array<ImageChannel, 4>& channels, std::array<bool, UniformLocations::Count>& active,
    std::string& error)
{
    struct ManagedUniform
    {
        const char* name;
        int location;
        GLenum type;
        int count;
    };
    const std::array managed {
        ManagedUniform { "iResolution", UniformLocations::Resolution, GL_FLOAT_VEC3, 1 },
        ManagedUniform { "iTime", UniformLocations::Time, GL_FLOAT, 1 },
        ManagedUniform { "iTimeDelta", UniformLocations::TimeDelta, GL_FLOAT, 1 },
        ManagedUniform { "iFrameRate", UniformLocations::FrameRate, GL_FLOAT, 1 },
        ManagedUniform { "iSampleRate", UniformLocations::SampleRate, GL_FLOAT, 1 },
        ManagedUniform { "iFrame", UniformLocations::Frame, GL_INT, 1 },
        ManagedUniform { "iMouse", UniformLocations::Mouse, GL_FLOAT_VEC4, 1 },
        ManagedUniform { "iDate", UniformLocations::Date, GL_FLOAT_VEC4, 1 },
        ManagedUniform { "iChannelTime", UniformLocations::ChannelTime, GL_FLOAT, 4 },
        ManagedUniform { "iChannelResolution", UniformLocations::ChannelResolution, GL_FLOAT_VEC3, 4 },
        ManagedUniform { "iChannel0", UniformLocations::Channel0, channelType(channels[0]).uniform, 1 },
        ManagedUniform { "iChannel1", UniformLocations::Channel1, channelType(channels[1]).uniform, 1 },
        ManagedUniform { "iChannel2", UniformLocations::Channel2, channelType(channels[2]).uniform, 1 },
        ManagedUniform { "iChannel3", UniformLocations::Channel3, channelType(channels[3]).uniform, 1 },
        ManagedUniform { prepared.internalName.c_str(), UniformLocations::Internal, GL_INT, 1 }
    };
    auto resourceCount = 0;
    glGetProgramInterfaceiv(program, GL_UNIFORM, GL_ACTIVE_RESOURCES, &resourceCount);
    constexpr std::array<GLenum, 4> properties { GL_LOCATION, GL_TYPE, GL_ARRAY_SIZE, GL_BLOCK_INDEX };
    for (auto index = 0; index < resourceCount; ++index)
    {
        std::array<GLint, 4> values {};
        glGetProgramResourceiv(program, GL_UNIFORM, static_cast<GLuint>(index),
            static_cast<GLsizei>(properties.size()), properties.data(), static_cast<GLsizei>(values.size()),
            nullptr, values.data());
        const auto location = values[0];
        const auto type = static_cast<GLenum>(values[1]);
        const auto size = values[2];
        if (values[3] >= 0)
        {
            error = "Uniform blocks are unsupported";
            return false;
        }
        if (location < 0)
            continue;
        const auto isManaged = location < UniformLocations::Count;
        if (!isManaged)
        {
            if (isSamplerType(type))
            {
                error = "Unsupported sampler";
                return false;
            }
            continue;
        }
        const auto match = std::ranges::find_if(managed, [&](const ManagedUniform& item)
        {
            return location >= item.location && location < item.location + item.count;
        });
        if (match == managed.end() || match->name[0] == '\0' || match->type != type)
        {
            error = "Unexpected uniform in a reserved location";
            return false;
        }
        const auto mapped = prepared.uniformNames.find(match->name);
        if (mapped == prepared.uniformNames.end())
        {
            error = "Missing offline metadata for a managed uniform";
            return false;
        }
        const auto offline = std::ranges::find_if(prepared.uniforms, [&](const OfflineUniform& item)
        {
            return sameUniformName(item.name, mapped->second) && item.location == match->location &&
                item.type == static_cast<int>(type);
        });
        if (offline == prepared.uniforms.end())
        {
            error = "Uniform reflection does not match its reserved location";
            return false;
        }
        const auto first = location - match->location;
        const auto available = std::min({ size, match->count - first, offline->size - first });
        if (available <= 0 || (isSamplerType(type) && (match->count != 1 || size != 1)))
        {
            error = "Invalid managed uniform array size";
            return false;
        }
        for (auto element = 0; element < available; ++element)
            active[static_cast<std::size_t>(location + element)] = true;
    }
    return true;
}

static bool detectSpirvSupport()
{
    auto formatCount = 0;
    glGetIntegerv(GL_NUM_SHADER_BINARY_FORMATS, &formatCount);
    std::vector<GLint> formats(static_cast<std::size_t>(std::max(formatCount, 0)));
    if (!formats.empty())
        glGetIntegerv(GL_SHADER_BINARY_FORMATS, formats.data());
    const auto advertised = std::ranges::find(formats, GL_SHADER_BINARY_FORMAT_SPIR_V) != formats.end();
    return ImageRenderer::isSpirvCapabilityUsable(GLEW_VERSION_4_6, GLEW_ARB_gl_spirv,
        glShaderBinary != nullptr, glSpecializeShader != nullptr, glSpecializeShaderARB != nullptr, advertised);
}

bool ImageRenderer::isSpirvCapabilityUsable(const bool core46, const bool arb, const bool shaderBinary,
    const bool coreSpecialize, const bool arbSpecialize, const bool advertisedFormat)
{
    return shaderBinary && advertisedFormat && ((core46 && coreSpecialize) || (arb && arbSpecialize));
}

bool ImageRenderer::getSpirvSupported() const
{
    return spirvSupported;
}

bool ImageRenderer::getSpirvEnabled() const
{
    return spirvEnabled;
}

bool ImageRenderer::setSpirvEnabled(const bool enabled)
{
    const auto effective = enabled && spirvSupported;
    if (spirvEnabled == effective)
        return false;
    spirvEnabled = effective;
    invalidatePreparation();
    return true;
}


SpirvOptimization ImageRenderer::getSpirvOptimization() const
{
    return spirvOptimization;
}

bool ImageRenderer::setSpirvOptimization(const SpirvOptimization optimization)
{
    if (spirvOptimization == optimization)
        return false;
    spirvOptimization = optimization;
    if (spirvEnabled)
        invalidatePreparation();
    return true;
}


bool ImageRenderer::getSpirvDontInline() const
{
    return spirvDontInline;
}

bool ImageRenderer::setSpirvDontInline(const bool enabled)
{
    if (spirvDontInline == enabled)
        return false;
    spirvDontInline = enabled;
    if (spirvEnabled)
        invalidatePreparation();
    return true;
}


bool ImageRenderer::getSpirvDontUnroll() const
{
    return spirvDontUnroll;
}

bool ImageRenderer::setSpirvDontUnroll(const bool enabled)
{
    if (spirvDontUnroll == enabled)
        return false;
    spirvDontUnroll = enabled;
    if (spirvEnabled)
        invalidatePreparation();
    return true;
}


ImageRenderer::ImageRenderer(ShaderPreparationWorker::Prepare prepare)
    : shaderWorker(std::move(prepare))
{
    while (glGetError() != GL_NO_ERROR)
    {
    }
    spirvSupported = detectSpirvSupport();
    GLint timerBits = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &timerBits);
    if (timerBits > 0)
        glGenQueries(static_cast<GLsizei>(frameQueries.size()), frameQueries.data());
    for (auto& slot : soundSlots)
    {
        glGenTextures(1, &slot.texture);
        glBindTexture(GL_TEXTURE_2D, slot.texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RG32F, Audio::textureWidth, Audio::textureHeight);
        glGenFramebuffers(1, &slot.framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, slot.framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, slot.texture, 0);
        glGenBuffers(1, &slot.buffer);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER, Audio::blockBytes, nullptr, GL_STREAM_READ);
        const auto complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        slot.unusable = glGetError() != GL_NO_ERROR || !complete || !slot.texture || !slot.framebuffer || !slot.buffer;
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGenVertexArrays(1, &vao);
    glGenFramebuffers(1, &framebuffer);
    glGenTextures(1, &imageOutput);
    glGenTextures(1, &fallback);
    glGenTextures(1, &keyboardTexture);
    glBindTexture(GL_TEXTURE_2D, keyboardTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, KeyboardWidth, KeyboardRows);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    static constexpr unsigned char black[] = {0, 0, 0, 255};
    glBindTexture(GL_TEXTURE_2D, fallback);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

ImageRenderer::~ImageRenderer()
{
    glDeleteQueries(static_cast<GLsizei>(frameQueries.size()), frameQueries.data());
    for (const auto& slot : soundSlots)
    {
        if (slot.fence)
            glDeleteSync(static_cast<GLsync>(slot.fence));
        glDeleteBuffers(1, &slot.buffer);
        glDeleteFramebuffers(1, &slot.framebuffer);
        glDeleteTextures(1, &slot.texture);
    }
    glDeleteTextures(1, &captureTexture);
    glDeleteFramebuffers(1, &captureReadFramebuffer);
    glDeleteFramebuffers(1, &captureDrawFramebuffer);
    for (auto& buffer : buffers)
        glDeleteTextures(2, buffer.textures.data());
    glDeleteTextures(2, cube.textures.data());
    glDeleteTextures(2, volume.textures.data());
    glDeleteTextures(1, &keyboardTexture);
    glDeleteTextures(1, &fallback);
    glDeleteTextures(1, &imageOutput);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteVertexArrays(1, &vao);
}

ImageRenderer::Pass::~Pass()
{
    release();
}

ImageRenderer::Pass::Pass(Pass&& other) noexcept
{
    *this = std::move(other);
}

ImageRenderer::Pass& ImageRenderer::Pass::operator=(Pass&& other) noexcept
{
    if (this != &other)
    {
        release();
        program = std::exchange(other.program, 0);
        textures = std::exchange(other.textures, {});
        samplers = std::exchange(other.samplers, {});
        targets = other.targets;
        mipmaps = other.mipmaps;
        keyboards = other.keyboards;
        cubes = other.cubes;
        volumes = other.volumes;
        videos = other.videos;
        videoFlipY = other.videoFlipY;
        activeUniforms = other.activeUniforms;
        widths = other.widths;
        heights = other.heights;
        depths = other.depths;
        buffers = other.buffers;
    }
    return *this;
}

void ImageRenderer::Pass::release()
{
    glDeleteProgram(program);
    glDeleteTextures(4, textures.data());
    glDeleteSamplers(4, samplers.data());
    program = 0;
    textures = {};
    samplers = {};
}

bool ImageRenderer::compile(
    const std::string& source,
    const std::array<ImageChannel, 4>& channels,
    std::string& error,
    std::vector<ShaderDiagnostic>* diagnostics)
{
    ImageProject project;
    project.image = {source, channels};
    return compile(project, error, diagnostics);
}

bool ImageRenderer::compile(const ImageProject& project, std::string& error, std::vector<ShaderDiagnostic>* diagnostics)
{
    const auto generation = submitPreparation(project);
    auto prepared = shaderWorker.wait(generation);
    if (!prepared)
    {
        error = "Shader preparation did not complete";
        return false;
    }
    return publishPrepared(project, std::move(*prepared), error, diagnostics);
}

std::uint64_t ImageRenderer::submitPreparation(const ImageProject& project)
{
    ShaderLimits limits;
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &limits.fragmentUniformComponents);
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &limits.textureImageUnits);
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &limits.combinedTextureImageUnits);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &limits.drawBuffers);
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &limits.vertexUniformComponents);
    glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &limits.vertexTextureImageUnits);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &limits.vertexAttribs);
    glGetIntegerv(GL_MAX_VARYING_FLOATS, &limits.varyingFloats);
    glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &limits.fragmentInputComponents);
    glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &limits.vertexOutputComponents);
    glGetIntegerv(GL_MIN_PROGRAM_TEXEL_OFFSET, &limits.minProgramTexelOffset);
    glGetIntegerv(GL_MAX_PROGRAM_TEXEL_OFFSET, &limits.maxProgramTexelOffset);
    glGetIntegerv(GL_MAX_FRAGMENT_IMAGE_UNIFORMS, &limits.fragmentImageUniforms);
    glGetIntegerv(GL_MAX_FRAGMENT_ATOMIC_COUNTERS, &limits.fragmentAtomicCounters);
    glGetIntegerv(GL_MAX_SAMPLES, &limits.samples);
    std::vector<ShaderPreparationInput> inputs;
    for (int i = 0; i < PassCount; ++i)
    {
        const ImagePass* pass = i == SoundPassIndex ? (project.sound ? &*project.sound : nullptr) :
            i == ImagePassIndex ? &project.image : i == CubePassIndex ? (project.cubeA ? &*project.cubeA : nullptr) :
            i == VolumePassIndex ? (project.volumeA ? &*project.volumeA : nullptr) :
            project.buffers[i] ? &*project.buffers[i] : nullptr;
        if (!pass)
            continue;
        ShaderPreparationInput input;
        input.common = project.common;
        input.source = pass->source;
        input.passSource = i == SoundPassIndex ? ShaderSource::Sound :
            i == ImagePassIndex ? ShaderSource::Image : i == CubePassIndex ? ShaderSource::CubeA :
            i == VolumePassIndex ? ShaderSource::VolumeA : Project::bufferSourceId(i);
        input.limits = limits;
        input.spirv = spirvEnabled;
        input.spirvOptimization = spirvOptimization;
        input.spirvDontInline = spirvDontInline;
        input.spirvDontUnroll = spirvDontUnroll;
        for (auto slot = 0; slot < 4; ++slot)
            input.samplers[slot] = channelType(pass->channels[slot]).sampler;
        inputs.emplace_back(std::move(input));
    }
    shaderGeneration = shaderWorker.submit(std::move(inputs));
    return shaderGeneration;
}

void ImageRenderer::invalidatePreparation()
{
    shaderWorker.invalidate();
    shaderGeneration = 0;
}

std::optional<ShaderPreparationResult> ImageRenderer::pollPreparation()
{
    return shaderWorker.poll();
}

std::optional<ShaderPreparationResult> ImageRenderer::waitPreparation(
    const std::uint64_t generation, const std::chrono::milliseconds timeout)
{
    return shaderWorker.waitFor(generation, timeout);
}

std::optional<ShaderPreparationResult> ImageRenderer::waitPreparation(const std::uint64_t generation)
{
    return shaderWorker.wait(generation);
}

static ProgramBinary retrieveProgramBinary(const unsigned program)
{
    GLint size = 0;
    glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &size);
    if (size <= 0)
        return {};
    ProgramBinary binary;
    binary.bytes.resize(static_cast<std::size_t>(size));
    GLsizei written = 0;
    GLenum format = 0;
    glGetProgramBinary(program, size, &written, &format, binary.bytes.data());
    if (written <= 0 || written > size)
        return {};
    binary.bytes.resize(static_cast<std::size_t>(written));
    binary.format = format;
    return binary;
}

std::vector<ProgramBinary> captureProgramBinaries(const std::span<const unsigned> programs, const int formats)
{
    if (formats <= 0)
        return {};
    auto binaries = std::vector<ProgramBinary>(programs.size());
    for (auto index = std::size_t { 0 }; index < programs.size(); ++index)
        if (programs[index] != 0)
            binaries[index] = retrieveProgramBinary(programs[index]);
    return binaries;
}

bool ImageRenderer::publishPrepared(const ImageProject& project, const ShaderPreparationResult& prepared,
    std::string& error, std::vector<ShaderDiagnostic>* diagnostics, double* driverDuration, bool* shaderFailure,
    std::vector<ProgramBinary>* binaries, const bool saveSuccessfulBinaries)
{
    if (binaries != nullptr)
        binaries->clear();
    auto elapsed = 0.0;
    if (shaderFailure != nullptr)
        *shaderFailure = false;
    error.clear();
    if (diagnostics != nullptr)
        diagnostics->clear();
    if (shaderGeneration == 0 || prepared.generation != shaderGeneration)
    {
        error = "Shader preparation was superseded";
        return false;
    }
    if (driverDuration != nullptr)
        *driverDuration = 0.0;
    const auto validInputs = [&](const ImagePass& pass)
    {
        return std::ranges::all_of(pass.channels, [&](const ImageChannel& channel)
        {
            if (channel.cubeA || channel.volumeA)
                return (channel.cubeA != channel.volumeA) &&
                    (channel.cubeA ? project.cubeA.has_value() : project.volumeA.has_value()) &&
                    channel.buffer < 0 && !channel.keyboard && channel.width == 0 && channel.height == 0 &&
                    std::ranges::all_of(channel.pixels, [](const auto& pixels) { return pixels.empty(); });
            return true;
        });
    };
    if (!validInputs(project.image) || (project.cubeA && !validInputs(*project.cubeA)) ||
        (project.volumeA && !validInputs(*project.volumeA)) ||
        (project.sound && !validInputs(*project.sound)) ||
        std::ranges::any_of(project.buffers, [&](const auto& pass) { return pass && !validInputs(*pass); }))
    {
        error = "Invalid Cube A or Volume A channel reference";
        return false;
    }
    if (!prepared.error.empty())
    {
        error = prepared.error;
        if (shaderFailure != nullptr)
            *shaderFailure = true;
        return false;
    }
    auto passCount = std::size_t { 1 };
    for (const auto& pass : project.buffers)
        passCount += pass.has_value() ? 1 : 0;
    passCount += project.cubeA.has_value() ? 1 : 0;
    passCount += project.volumeA.has_value() ? 1 : 0;
    passCount += project.sound.has_value() ? 1 : 0;
    if (prepared.shaders.size() != passCount)
    {
        error = "Prepared shader project does not match the render project";
        return false;
    }
    if (spirvEnabled && (!spirvSupported || prepared.vertex.spirv.empty()))
    {
        error = "Vertex shader: Missing supported SPIR-V module";
        return false;
    }
    for (const auto& fragment : prepared.shaders)
    {
        if (fragment.error.empty() && (fragment.spirv.empty() == spirvEnabled))
        {
            error = "Shader preparation returned inconsistent shader formats";
            return false;
        }
    }
    auto shaderIndex = std::size_t { 0 };
    std::array<Pass, PassCount> candidates{};
    // The IDs refer only to candidates from this request, in preparation order.
    std::array<unsigned, PassCount> linkedPrograms{};
    const auto captureBinaries = [&]
    {
        if (binaries == nullptr)
            return;
        GLint formats = 0;
        glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
        try
        {
            *binaries = captureProgramBinaries(std::span(linkedPrograms).first(prepared.shaders.size()), formats);
        }
        catch (const std::bad_alloc&)
        {
            // Optional diagnostic artifacts must not prevent publication.
            binaries->clear();
        }
    };
    const auto hasValidFragment = std::ranges::any_of(prepared.shaders,
        [](const auto& fragment) { return fragment.error.empty(); });
    const auto vertexStarted = std::chrono::steady_clock::now();
    struct VertexShader
    {
        unsigned id;
        ~VertexShader()
        {
            if (id != 0)
                glDeleteShader(id);
        }
    } vertex{!hasValidFragment ? 0u : spirvEnabled ? spirvShader(GL_VERTEX_SHADER, prepared.vertex.spirv, error) :
        shader(GL_VERTEX_SHADER, fullscreenVertexShader, error)};
    if (hasValidFragment)
        elapsed += std::chrono::duration<double>(std::chrono::steady_clock::now() - vertexStarted).count();
    if (driverDuration != nullptr)
        *driverDuration = elapsed;
    if (hasValidFragment && !vertex.id)
    {
        error = "Vertex shader: " + error;
        if (shaderFailure != nullptr)
            *shaderFailure = true;
        return false;
    }
    bool failed = false;
    bool anyShaderFailure = false;
    for (int i = 0; i < PassCount; ++i)
    {
        const ImagePass* pass = i == SoundPassIndex ? (project.sound ? &*project.sound : nullptr) :
            i == ImagePassIndex ? &project.image : i == CubePassIndex ? (project.cubeA ? &*project.cubeA : nullptr) :
            i == VolumePassIndex ? (project.volumeA ? &*project.volumeA : nullptr) :
            project.buffers[i] ? &*project.buffers[i] : nullptr;
        if (!pass)
            continue;
        const auto name = i == SoundPassIndex ? std::string("Sound") :
            i == ImagePassIndex ? std::string("Image") : i == CubePassIndex ? std::string("Cube A") :
            i == VolumePassIndex ? std::string("Volume A") :
            std::string("Buffer ") + char('A' + i);
        auto passError = std::string{};
        std::vector<ShaderDiagnostic> passDiagnostics;
        auto* output = diagnostics != nullptr ? &passDiagnostics : nullptr;
        bool passShaderFailure = false;
        if (!compilePass(*pass, prepared.shaders[shaderIndex++], name, vertex.id, candidates[i],
            passError, output, elapsed, passShaderFailure))
        {
            if (driverDuration != nullptr)
                *driverDuration = elapsed;
            anyShaderFailure |= passShaderFailure;
            if (shaderFailure != nullptr && passShaderFailure)
                *shaderFailure = true;
            if (diagnostics != nullptr)
            {
                // Common is compiled once per pass. Match occurrences against prior passes so
                // repeated messages within one compiler log are preserved.
                std::vector<bool> matched(diagnostics->size());
                for (auto& item : passDiagnostics)
                {
                    auto duplicate = false;
                    if (item.source == ShaderSource::Common)
                    {
                        for (std::size_t index = 0; index < matched.size(); ++index)
                        {
                            const auto& existing = (*diagnostics)[index];
                            if (!matched[index] && existing.source == item.source && existing.line == item.line &&
                                existing.column == item.column && existing.message == item.message)
                            {
                                matched[index] = true;
                                duplicate = true;
                                break;
                            }
                        }
                    }
                    if (!duplicate)
                        diagnostics->emplace_back(std::move(item));
                }
            }
            if (!error.empty())
                error += '\n';
            error += passError;
            failed = true;
            if (diagnostics == nullptr)
            {
                if (anyShaderFailure)
                    captureBinaries();
                return false;
            }
        }
        else
            linkedPrograms[shaderIndex - 1] = candidates[i].program;
    }
    if (driverDuration != nullptr)
        *driverDuration = elapsed;
    if (failed)
    {
        if (anyShaderFailure)
            captureBinaries();
        return false;
    }
    std::map<std::uint64_t, std::shared_ptr<VideoTexture>> candidateVideos;
    const auto stageVideos = [&](const ImagePass& pass)
    {
        for (const auto& channel : pass.channels)
        {
            if (channel.videoId == 0) continue;
            if (const auto found = candidateVideos.find(channel.videoId); found != candidateVideos.end())
            {
                if (found->second->width != channel.width || found->second->height != channel.height)
                {
                    error = "Inconsistent video dimensions";
                    return false;
                }
                continue;
            }
            if (const auto existing = videos.find(channel.videoId); existing != videos.end())
            {
                if (existing->second->width != channel.width || existing->second->height != channel.height)
                {
                    error = "Video dimensions changed";
                    return false;
                }
                candidateVideos.emplace(channel.videoId, existing->second);
                continue;
            }
            auto video = std::make_shared<VideoTexture>();
            if (!video->create(channel.width, channel.height, error) ||
                !video->upload(channel.videoFirstFrame, 0, error))
                return false;
            candidateVideos.emplace(channel.videoId, std::move(video));
        }
        return true;
    };
    if (!stageVideos(project.image) || (project.cubeA && !stageVideos(*project.cubeA)) ||
        (project.volumeA && !stageVideos(*project.volumeA)) || (project.sound && !stageVideos(*project.sound)))
        return false;
    for (const auto& pass : project.buffers)
        if (pass && !stageVideos(*pass)) return false;
    std::array<Buffer, 4> added{};
    std::array<bool, 4> replaceBuffer{};
    for (int i = 0; i < 4; ++i)
        replaceBuffer[i] = !candidates[i].program || !passes[i].program ||
            project.bufferGenerations[i] != bufferGenerations[i];
    if (targetWidth > 0)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (candidates[i].program && replaceBuffer[i] && !createBuffer(targetWidth, targetHeight, added[i]))
            {
                for (auto& buffer : added)
                    glDeleteTextures(2, buffer.textures.data());
                error = "Cannot create buffer targets";
                return false;
            }
        }
    }
    Buffer addedCube;
    const bool replaceCube = !candidates[CubePassIndex].program || !passes[CubePassIndex].program ||
        project.cubeGeneration != cubeGeneration;
    if (candidates[CubePassIndex].program && replaceCube && !createCube(addedCube))
    {
        for (auto& buffer : added)
            glDeleteTextures(2, buffer.textures.data());
        error = "Cannot create Cube A targets";
        return false;
    }
    Buffer addedVolume;
    const bool replaceVolume = !candidates[VolumePassIndex].program || !passes[VolumePassIndex].program ||
        project.volumeGeneration != volumeGeneration;
    if (candidates[VolumePassIndex].program && replaceVolume && !createVolume(addedVolume))
    {
        glDeleteTextures(2, addedCube.textures.data());
        for (auto& buffer : added)
            glDeleteTextures(2, buffer.textures.data());
        error = "Cannot create Volume A targets";
        return false;
    }
    if (replaceVolume)
    {
        glDeleteTextures(2, volume.textures.data());
        volume = addedVolume;
    }
    if (replaceCube)
    {
        glDeleteTextures(2, cube.textures.data());
        cube = addedCube;
    }
    for (int i = 0; i < 4; ++i)
    {
        if (replaceBuffer[i])
        {
            captureValid[i] = false;
            glDeleteTextures(2, buffers[i].textures.data());
            buffers[i] = added[i];
        }
    }
    if (passes[SoundPassIndex].program && !candidates[SoundPassIndex].program)
        resetSound();
    for (int i = 0; i < PassCount; ++i)
    {
        passes[i] = std::move(candidates[i]);
    }
    videos = std::move(candidateVideos);
    bufferGenerations = project.bufferGenerations;
    cubeGeneration = project.cubeGeneration;
    volumeGeneration = project.volumeGeneration;
    imageDirty = true;
    resetGpuFrameTimes();
    if (saveSuccessfulBinaries)
        captureBinaries();
    return true;
}

bool ImageRenderer::compilePass(
    const ImagePass& pass,
    const PreparedShader& prepared,
    const std::string& name,
    unsigned vertexShader,
    Pass& result,
    std::string& error,
    std::vector<ShaderDiagnostic>* diagnostics,
    double& driverDuration,
    bool& shaderFailure)
{
    const auto& channels = pass.channels;
    error.clear();
    for (const auto& c : channels)
    {
        if (c.buffer < -1 || c.buffer > 3)
        {
            error = name + ": Invalid buffer reference";
            return false;
        }
        if (c.buffer >= 0)
            continue;
        if (c.width < 0 || c.height < 0 || ((c.width == 0) != (c.height == 0)) ||
            (c.width && c.kind == StaticMediaKind::Volume && c.depth <= 0))
        {
            error = name + ": Invalid image dimensions";
            return false;
        }
        if (c.width && (c.format.channels < 1 || c.format.channels > 4 ||
            (c.kind == StaticMediaKind::Volume &&
             ((c.format.channels != 1 && c.format.channels != 4) ||
              c.format.componentType != PixelFormat::ComponentType::UInt8)) ||
            (c.format.componentType != PixelFormat::ComponentType::UInt8 &&
             c.format.componentType != PixelFormat::ComponentType::UInt16)))
        {
            error = name + ": Invalid image format";
            return false;
        }
        if (c.videoId != 0 && (c.width <= 0 || c.height <= 0 || c.kind != StaticMediaKind::Texture2D ||
            c.keyboard || c.cubeA || c.volumeA || c.buffer >= 0))
        {
            error = name + ": Invalid video channel";
            return false;
        }
        if (c.width && c.videoId == 0)
        {
            std::size_t size = static_cast<std::size_t>(c.format.channels) *
                (c.format.componentType == PixelFormat::ComponentType::UInt16 ? 2u : 1u);
            const int depth = c.kind == StaticMediaKind::Volume ? c.depth : 1;
            for (const int axis : {c.width, c.height, depth})
            {
                if (static_cast<std::size_t>(axis) > std::numeric_limits<std::size_t>::max() / size)
                {
                    error = name + ": Invalid image dimensions";
                    return false;
                }
                size *= static_cast<std::size_t>(axis);
            }
            for (int f = 0; f < (c.kind == StaticMediaKind::Cubemap ? 6 : 1); ++f)
                if ((c.kind == StaticMediaKind::Cubemap && c.width != c.height) || c.pixels[f].size() != size)
                {
                    error = name + ": Invalid image pixels";
                    return false;
                }
        }
    }
    if (!prepared.error.empty())
    {
        shaderFailure = true;
        if (diagnostics != nullptr)
            *diagnostics = prepared.diagnostics;
        const auto stage = prepared.errorStage.empty() ? std::string("ANGLE") : prepared.errorStage;
        if (stage == "ANGLE")
            error = name + " (ANGLE; source 1: Common, source 2: " + name + "): " + prepared.error;
        else
            error = name + " (" + stage + ", translated shader): " + prepared.error;
        return false;
    }
    const auto& uniformNames = prepared.uniformNames;
    const auto& faceUniform = prepared.internalName;
    const auto fragmentStarted = std::chrono::steady_clock::now();
    auto fs = prepared.spirv.empty() ? shader(GL_FRAGMENT_SHADER, prepared.source, error) :
        spirvShader(GL_FRAGMENT_SHADER, prepared.spirv, error);
    driverDuration += std::chrono::duration<double>(std::chrono::steady_clock::now() - fragmentStarted).count();
    if (!fs)
    {
        shaderFailure = true;
        error = name + " (driver, translated shader): " + error;
        return false;
    }
    unsigned candidate = glCreateProgram();
    glProgramParameteri(candidate, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glAttachShader(candidate, vertexShader);
    glAttachShader(candidate, fs);
    const auto linkStarted = std::chrono::steady_clock::now();
    glLinkProgram(candidate);
    int ok = 0;
    glGetProgramiv(candidate, GL_LINK_STATUS, &ok);
    driverDuration += std::chrono::duration<double>(std::chrono::steady_clock::now() - linkStarted).count();
    glDeleteShader(fs);
    if (!ok)
    {
        shaderFailure = true;
        int len = 0;
        glGetProgramiv(candidate, GL_INFO_LOG_LENGTH, &len);
        error.resize(std::max(len, 1));
        int written = 0;
        glGetProgramInfoLog(candidate, len, &written, error.data());
        error.resize(static_cast<std::size_t>(written));
        error = name + ": " + error;
        glDeleteProgram(candidate);
        return false;
    }
    int blocks = 0;
    glGetProgramiv(candidate, GL_ACTIVE_UNIFORM_BLOCKS, &blocks);
    if (blocks)
    {
        error = name + ": Uniform blocks are unsupported";
        glDeleteProgram(candidate);
        return false;
    }
    if (!prepared.spirv.empty())
    {
        if (!validateSpirvUniforms(candidate, prepared, channels, result.activeUniforms, error))
        {
            error = name + ": " + error;
            glDeleteProgram(candidate);
            return false;
        }
    }
    else
    {
        int count = 0;
        glGetProgramiv(candidate, GL_ACTIVE_UNIFORMS, &count);
        for (int i = 0; i < count; ++i)
        {
            char uniformName[256];
            int size;
            unsigned type;
            glGetActiveUniform(candidate, i, sizeof(uniformName), nullptr, &size, &type, uniformName);
            const auto sampler = isSamplerType(type);
            bool channel = false;
            for (int slot = 0; slot < 4; ++slot)
                if (const auto it = uniformNames.find("iChannel" + std::to_string(slot));
                    it != uniformNames.end() && uniformName == it->second && size == 1 &&
                    type == channelType(channels[slot]).uniform)
                    channel = true;
            if (sampler && !channel)
            {
                std::string originalName = uniformName;
                for (const auto& [original, mapped] : uniformNames)
                    if (originalName == mapped || originalName.starts_with(mapped + "["))
                    {
                        originalName.replace(0, mapped.size(), original);
                        break;
                    }
                error = name + ": Unsupported sampler: " + originalName;
                glDeleteProgram(candidate);
                return false;
            }
        }
    }
    int max2d = 0, maxCube = 0, max3d = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max2d);
    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maxCube);
    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &max3d);
    for (const auto& c : channels)
    {
        const int limit = c.kind == StaticMediaKind::Cubemap ? maxCube :
            c.kind == StaticMediaKind::Volume ? max3d : max2d;
        if (c.buffer < 0 && (c.width > limit || c.height > limit ||
            (c.kind == StaticMediaKind::Volume && c.depth > limit)))
        {
            error = name + ": Texture exceeds device limits";
            glDeleteProgram(candidate);
            return false;
        }
    }
    while (glGetError() != GL_NO_ERROR)
    {
    }
    GLint unpackBuffer = 0, alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0, swapBytes = 0;
    GLint imageHeight = 0, skipImages = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
    glGetIntegerv(GL_UNPACK_SWAP_BYTES, &swapBytes);
    glGetIntegerv(GL_UNPACK_IMAGE_HEIGHT, &imageHeight);
    glGetIntegerv(GL_UNPACK_SKIP_IMAGES, &skipImages);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    std::array<unsigned, 4> uploaded{};
    std::array<unsigned, 4> samplers{};
    glGenSamplers(4, samplers.data());
    for (int i = 0; i < 4; ++i)
        if (channels[i].buffer < 0 && channels[i].width && !channels[i].keyboard && channels[i].videoId == 0)
        {
            const auto& c = channels[i];
            const auto target = channelType(c).target;
            glGenTextures(1, &uploaded[i]);
            glBindTexture(target, uploaded[i]);
            constexpr GLenum external[] = {GL_RED, GL_RG, GL_RGB, GL_RGBA};
            constexpr GLint internal8[] = {GL_R8, GL_RG8, GL_RGB8, GL_RGBA8};
            constexpr GLint internal16[] = {GL_R16, GL_RG16, GL_RGB16, GL_RGBA16};
            const bool is16 = c.format.componentType == PixelFormat::ComponentType::UInt16;
            if (c.kind == StaticMediaKind::Volume)
                glTexImage3D(target, 0, internal8[c.format.channels - 1], c.width, c.height, c.depth, 0,
                             external[c.format.channels - 1], GL_UNSIGNED_BYTE, c.pixels[0].data());
            else
                for (int f = 0; f < (c.kind == StaticMediaKind::Cubemap ? 6 : 1); ++f)
                    glTexImage2D(
                        c.kind == StaticMediaKind::Cubemap ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : GL_TEXTURE_2D,
                        0, is16 ? internal16[c.format.channels - 1] : internal8[c.format.channels - 1],
                        c.width, c.height, 0, external[c.format.channels - 1],
                        is16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, c.pixels[f].data());
            if (c.filter == ImageChannel::Filter::Mipmap)
                glGenerateMipmap(target);
        }
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, swapBytes);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, imageHeight);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, skipImages);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
    const bool anisotropySupported = GLEW_VERSION_4_6 || GLEW_ARB_texture_filter_anisotropic ||
        GLEW_EXT_texture_filter_anisotropic;
    GLfloat maxAnisotropy = 1.0f;
    if (anisotropySupported)
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maxAnisotropy);
    for (int i = 0; i < 4; ++i)
    {
        const auto& c = channels[i];
        const bool bound = c.buffer >= 0 || c.width > 0 || c.keyboard || c.cubeA || c.volumeA;
        glSamplerParameteri(samplers[i],
                            GL_TEXTURE_MIN_FILTER,
                            !bound || c.keyboard || c.filter == ImageChannel::Filter::Nearest ? GL_NEAREST
                            : c.filter == ImageChannel::Filter::Mipmap          ? GL_LINEAR_MIPMAP_LINEAR
                                                                                : GL_LINEAR);
        glSamplerParameteri(samplers[i],
                            GL_TEXTURE_MAG_FILTER,
                            !bound || c.keyboard || c.filter == ImageChannel::Filter::Nearest ? GL_NEAREST : GL_LINEAR);
        const auto wrap = bound && !c.keyboard && c.kind != StaticMediaKind::Cubemap && !c.cubeA && c.repeat
            ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_S, wrap);
        glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_T, wrap);
        glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_R, wrap);
        if (anisotropySupported && bound && !c.keyboard)
            glSamplerParameterf(samplers[i], GL_TEXTURE_MAX_ANISOTROPY,
                std::clamp(static_cast<float>(c.anisotropy), 1.0f, std::max(1.0f, maxAnisotropy)));
    }
    if (glGetError() != GL_NO_ERROR)
    {
        error = name + ": Texture upload failed";
        glDeleteTextures(4, uploaded.data());
        glDeleteSamplers(4, samplers.data());
        glDeleteProgram(candidate);
        return false;
    }
    // Query each element once: inactive elements must never receive uploads to a
    // location that the linker may have assigned to another uniform.
    if (prepared.spirv.empty())
    {
        const auto activate = [&](const std::string& original, const int location, const int elements = 1)
        {
            const auto found = uniformNames.find(original);
            if (found == uniformNames.end())
                return;
            for (auto i = 0; i < elements; ++i)
            {
                const auto mapped = found->second + (elements > 1 ? "[" + std::to_string(i) + "]" : "");
                const auto actual = glGetProgramResourceLocation(candidate, GL_UNIFORM, mapped.c_str());
                if (actual == location + i)
                    result.activeUniforms[static_cast<std::size_t>(location + i)] = true;
            }
        };
        activate("iResolution", UniformLocations::Resolution);
        activate("iTime", UniformLocations::Time);
        activate("iTimeDelta", UniformLocations::TimeDelta);
        activate("iFrameRate", UniformLocations::FrameRate);
        activate("iSampleRate", UniformLocations::SampleRate);
        activate("iFrame", UniformLocations::Frame);
        activate("iMouse", UniformLocations::Mouse);
        activate("iDate", UniformLocations::Date);
        activate("iChannelTime", UniformLocations::ChannelTime, 4);
        activate("iChannelResolution", UniformLocations::ChannelResolution, 4);
        activate("iChannel0", UniformLocations::Channel0);
        activate("iChannel1", UniformLocations::Channel1);
        activate("iChannel2", UniformLocations::Channel2);
        activate("iChannel3", UniformLocations::Channel3);
        if (!faceUniform.empty())
            activate(faceUniform, UniformLocations::Internal);
    }
    result.program = candidate;
    result.textures = uploaded;
    result.samplers = samplers;
    for (int i = 0; i < 4; ++i)
    {
        result.keyboards[i] = channels[i].keyboard;
        result.cubes[i] = channels[i].cubeA;
        result.volumes[i] = channels[i].volumeA;
        result.videos[i] = channels[i].videoId;
        result.videoFlipY[i] = channels[i].videoFlipY;
        result.targets[i] = channelType(channels[i]).target;
        result.mipmaps[i] = channels[i].filter == ImageChannel::Filter::Mipmap;
        result.widths[i] = channels[i].keyboard ? KeyboardWidth : channels[i].width;
        result.heights[i] = channels[i].keyboard ? KeyboardRows : channels[i].height;
        result.depths[i] = channels[i].kind == StaticMediaKind::Volume ? channels[i].depth : 1;
        result.buffers[i] = channels[i].buffer;
    }
    return true;
}

bool ImageRenderer::createBuffer(const int width, const int height, Buffer& buffer) const
{
    while (glGetError() != GL_NO_ERROR)
    {
    }
    glGenTextures(2, buffer.textures.data());
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    constexpr float zero[] = {0, 0, 0, 0};
    bool valid = true;
    for (const auto texture : buffer.textures)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            valid = false;
            break;
        }
        glClearBufferfv(GL_COLOR, 0, zero);
    }
    valid = glGetError() == GL_NO_ERROR && valid;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!valid)
    {
        glDeleteTextures(2, buffer.textures.data());
        buffer = {};
    }
    return valid;
}

bool ImageRenderer::createCube(Buffer& result) const
{
    GLint limit = 0, unpackBuffer = 0;
    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &limit);
    if (limit < CubeSize)
        return false;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(2, result.textures.data());
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    constexpr float zero[] = {0, 0, 0, 0};
    bool valid = true;
    for (const auto texture : result.textures)
    {
        glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (int face = 0; face < 6; ++face)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA16F,
                CubeSize, CubeSize, 0, GL_RGBA, GL_FLOAT, nullptr);
        for (int face = 0; face < 6; ++face)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, texture, 0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                valid = false;
                break;
            }
            glClearBufferfv(GL_COLOR, 0, zero);
        }
        if (!valid)
            break;
    }
    valid = glGetError() == GL_NO_ERROR && valid;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
    if (!valid)
    {
        glDeleteTextures(2, result.textures.data());
        result = {};
    }
    return valid;
}

bool ImageRenderer::createVolume(Buffer& result) const
{
    GLint limit = 0, unpackBuffer = 0;
    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &limit);
    if (limit < VolumeSize)
        return false;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(2, result.textures.data());
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    constexpr float zero[] = {0, 0, 0, 0};
    bool valid = true;
    for (const auto texture : result.textures)
    {
        glBindTexture(GL_TEXTURE_3D, texture);
        glTexImage3D(GL_TEXTURE_3D, 0, GL_R32F, VolumeSize, VolumeSize, VolumeSize, 0, GL_RED, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (int layer = 0; layer < VolumeSize; ++layer)
        {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                valid = false;
                break;
            }
            glClearBufferfv(GL_COLOR, 0, zero);
        }
        if (!valid)
            break;
    }
    valid = glGetError() == GL_NO_ERROR && valid;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
    if (!valid)
    {
        glDeleteTextures(2, result.textures.data());
        result = {};
    }
    return valid;
}

bool ImageRenderer::resize(const int width, const int height)
{
    int maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    if (width > maxSize || height > maxSize)
        return false;
    while (glGetError() != GL_NO_ERROR)
    {
    }
    unsigned output = 0;
    std::array<Buffer, 4> replacements{};
    glGenTextures(1, &output);
    glBindTexture(GL_TEXTURE_2D, output);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
    bool valid = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    valid = glGetError() == GL_NO_ERROR && valid;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    for (int i = 0; i < 4 && valid; ++i)
        if (passes[i].program)
            valid = createBuffer(width, height, replacements[i]);
    if (!valid)
    {
        glDeleteTextures(1, &output);
        for (auto& buffer : replacements)
            glDeleteTextures(2, buffer.textures.data());
        return false;
    }
    glDeleteTextures(1, &imageOutput);
    for (auto& buffer : buffers)
        glDeleteTextures(2, buffer.textures.data());
    imageOutput = output;
    buffers = replacements;
    targetWidth = width;
    targetHeight = height;
    captureValid.fill(false);
    imageDirty = true;
    return true;
}

void ImageRenderer::clearBuffers()
{
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    constexpr float zero[] = {0, 0, 0, 0};
    for (auto& buffer : buffers)
    {
        if (!buffer.textures[0])
            continue;
        buffer.current = 0;
        buffer.mipDirty = {true, true};
        for (const auto texture : buffer.textures)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            glClearBufferfv(GL_COLOR, 0, zero);
        }
    }
    if (cube.textures[0])
    {
        cube.current = 0;
        cube.mipDirty = {true, true};
        for (const auto texture : cube.textures)
            for (int face = 0; face < 6; ++face)
            {
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                    GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, texture, 0);
                glClearBufferfv(GL_COLOR, 0, zero);
            }
    }
    if (volume.textures[0])
    {
        volume.current = 0;
        volume.mipDirty = {true, true};
        for (const auto texture : volume.textures)
            for (int layer = 0; layer < VolumeSize; ++layer)
            {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
                glClearBufferfv(GL_COLOR, 0, zero);
            }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ImageRenderer::drawPass(const Pass& pass, unsigned target, const ImageFrame& frame, const int face,
    const unsigned soundFramebuffer, const int firstSample, const int layer)
{
    glBindFramebuffer(GL_FRAMEBUFFER, soundFramebuffer ? soundFramebuffer : framebuffer);
    if (layer >= 0)
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, 0, layer);
    else if (!soundFramebuffer)
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            face < 0 ? GL_TEXTURE_2D : GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, target, 0);
    const int width = soundFramebuffer ? Audio::textureWidth : layer >= 0 ? VolumeSize :
        face < 0 ? targetWidth : CubeSize;
    const int height = soundFramebuffer ? Audio::textureHeight : layer >= 0 ? VolumeSize :
        face < 0 ? targetHeight : CubeSize;
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DITHER);
    glDisable(GL_MULTISAMPLE);
    glDisable(GL_RASTERIZER_DISCARD);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(pass.program);
    glBindVertexArray(vao);
    const auto loc = [&pass](const int location)
    {
        return pass.activeUniforms[static_cast<std::size_t>(location)] ? location : -1;
    };
    glUniform3f(loc(UniformLocations::Resolution), width, height, layer >= 0 ? VolumeSize : 1);
    if (face >= 0 || soundFramebuffer || layer >= 0)
        glUniform1i(loc(UniformLocations::Internal), soundFramebuffer ? firstSample : layer >= 0 ? layer : face);
    glUniform1f(loc(UniformLocations::Time), frame.time);
    glUniform1f(loc(UniformLocations::TimeDelta), frame.delta);
    glUniform1f(loc(UniformLocations::FrameRate), frame.rate);
    glUniform1i(loc(UniformLocations::Frame), frame.frame);
    glUniform4fv(loc(UniformLocations::Mouse), 1, frame.mouse.data());
    glUniform4fv(loc(UniformLocations::Date), 1, frame.date.data());
    glUniform1f(loc(UniformLocations::SampleRate), static_cast<float>(Audio::sampleRate));
    float resolutions[12]{};
    float times[4]{};
    for (int i = 0; i < 4; ++i)
    {
        const int source = pass.buffers[i];
        const bool activeBuffer = source >= 0 && passes[source].program;
        const auto video = videos.find(pass.videos[i]);
        const bool activeVideo = video != videos.end() && video->second->layer >= 0;
        const unsigned texture = activeVideo ? video->second->views[pass.videoFlipY[i] ? 1 : 0]
                                     [static_cast<std::size_t>(video->second->layer)] :
                                 pass.volumes[i] ? volume.textures[volume.current] :
                                 pass.cubes[i] ? cube.textures[cube.current]
                                 : activeBuffer        ? buffers[source].textures[buffers[source].current]
                                 : source >= 0       ? fallback
                                 : pass.keyboards[i] ? keyboardTexture
                                 : pass.textures[i] ? pass.textures[i]
                                                    : fallback;
        glActiveTexture(GL_TEXTURE0 + i);
        const auto textureTarget = pass.volumes[i] ? GL_TEXTURE_3D : pass.cubes[i] ? GL_TEXTURE_CUBE_MAP :
            source < 0 && pass.textures[i] ? pass.targets[i] : GL_TEXTURE_2D;
        glBindTexture(textureTarget, texture);
        if (activeBuffer && pass.mipmaps[i])
        {
            auto& buffer = buffers[source];
            if (buffer.mipDirty[buffer.current])
            {
                glGenerateMipmap(GL_TEXTURE_2D);
                buffer.mipDirty[buffer.current] = false;
            }
        }
        if (pass.cubes[i] && pass.mipmaps[i] && cube.mipDirty[cube.current])
        {
            glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
            cube.mipDirty[cube.current] = false;
        }
        if (pass.volumes[i] && pass.mipmaps[i] && volume.mipDirty[volume.current])
        {
            glGenerateMipmap(GL_TEXTURE_3D);
            volume.mipDirty[volume.current] = false;
        }
        glBindSampler(i, source >= 0 && !activeBuffer ? 0 : pass.samplers[i]);
        if (activeVideo) times[i] = static_cast<float>(video->second->pts);
        constexpr std::array channelLocations { UniformLocations::Channel0, UniformLocations::Channel1,
            UniformLocations::Channel2, UniformLocations::Channel3 };
        glUniform1i(loc(channelLocations[static_cast<std::size_t>(i)]), i);
        const int channelWidth = pass.volumes[i] ? VolumeSize : pass.cubes[i] ? CubeSize :
            activeBuffer ? targetWidth : source >= 0 ? 0 : pass.widths[i];
        const int channelHeight = pass.volumes[i] ? VolumeSize : pass.cubes[i] ? CubeSize :
            activeBuffer ? targetHeight : source >= 0 ? 0 : pass.heights[i];
        resolutions[3 * i] = static_cast<float>(channelWidth);
        resolutions[3 * i + 1] = static_cast<float>(channelHeight);
        resolutions[3 * i + 2] = channelWidth ?
            static_cast<float>(pass.volumes[i] ? VolumeSize : activeBuffer || pass.cubes[i] ? 1 : pass.depths[i]) :
            0.0f;
    }
    for (auto i = 0; i < 4; ++i)
    {
        glUniform3fv(loc(UniformLocations::ChannelResolution + i), 1, &resolutions[3 * i]);
        glUniform1fv(loc(UniformLocations::ChannelTime + i), 1, &times[i]);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

bool ImageRenderer::uploadVideoFrame(const std::uint64_t id, const std::span<const std::uint8_t> rgba,
    const double pts, std::string& error)
{
    const auto found = videos.find(id);
    if (found == videos.end())
    {
        error = "Video is not published";
        return false;
    }
    if (!found->second->upload(rgba, pts, error)) return false;
    imageDirty = true;
    return true;
}

bool ImageRenderer::hasVideo(const std::uint64_t id) const
{
    return videos.contains(id);
}

void ImageRenderer::pollGpuFrameTimes()
{
    const auto now = FrameTimeAverage::Clock::now();
    while (pendingFrameQueries != 0)
    {
        const auto index = (nextFrameQuery + frameQueries.size() - pendingFrameQueries) % frameQueries.size();
        GLint available = GL_FALSE;
        glGetQueryObjectiv(frameQueries[index], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            break;
        GLuint64 nanoseconds = 0;
        glGetQueryObjectui64v(frameQueries[index], GL_QUERY_RESULT, &nanoseconds);
        --pendingFrameQueries;
        if (discardedFrameQueries != 0)
            --discardedFrameQueries;
        else
            gpuFrameTime.add(nanoseconds, now);
    }
    gpuFrameTime.update(now);
}

void ImageRenderer::resetGpuFrameTimes()
{
    // Pending query objects remain reserved until their results become available.
    discardedFrameQueries = pendingFrameQueries;
    gpuFrameTime = {};
}

std::optional<double> ImageRenderer::getGpuFrameTimeMs() const
{
    return gpuFrameTime.getMilliseconds();
}

bool ImageRenderer::render(const int width, const int height, const ImageFrame& frame, const bool advance,
    const std::function<void()>& soundService)
{
    pollGpuFrameTimes();
    if (!passes[ImagePassIndex].program || width <= 0 || height <= 0)
        return false;
    if ((width != targetWidth || height != targetHeight) && !resize(width, height))
        return false;
    if (advance || imageDirty)
    {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, keyboardTexture);
        GLint unpackBuffer = 0, alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0;
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glTexSubImage2D(
            GL_TEXTURE_2D, 0, 0, 0, KeyboardWidth, KeyboardRows, GL_RED, GL_UNSIGNED_BYTE, frame.keyboard.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
    }
    if (advance && resetPending)
    {
        clearBuffers();
        resetPending = false;
    }
    // One elapsed-time query covers all project passes, including scheduled Sound draws.
    // If the GPU is behind, skip measurement rather than waiting for a query slot.
    const bool measure = advance && frameQueries[nextFrameQuery] != 0 &&
        pendingFrameQueries < frameQueries.size();
    struct EndFrameQuery
    {
        bool active;
        ~EndFrameQuery()
        {
            if (active)
                glEndQuery(GL_TIME_ELAPSED);
        }
    } endFrameQuery{measure};
    if (measure)
    {
        glBeginQuery(GL_TIME_ELAPSED, frameQueries[nextFrameQuery]);
        nextFrameQuery = (nextFrameQuery + 1) % frameQueries.size();
        ++pendingFrameQueries;
    }
    if (advance)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (!passes[i].program)
                continue;
            auto& buffer = buffers[i];
            const int next = 1 - buffer.current;
            drawPass(passes[i], buffer.textures[next], frame);
            buffer.current = next;
            buffer.mipDirty[next] = true;
            captureValid[i] = true;
        }
        if (passes[CubePassIndex].program)
        {
            const int next = 1 - cube.current;
            for (int face = 0; face < 6; ++face)
                drawPass(passes[CubePassIndex], cube.textures[next], frame, face);
            cube.current = next;
            cube.mipDirty[next] = true;
        }
        if (passes[VolumePassIndex].program)
        {
            const int next = 1 - volume.current;
            for (int layer = 0; layer < VolumeSize; ++layer)
                drawPass(passes[VolumePassIndex], volume.textures[next], frame, -1, 0, 0, layer);
            volume.current = next;
            volume.mipDirty[next] = true;
        }
    }
    if (soundService)
        soundService();
    if (advance || imageDirty)
    {
        drawPass(passes[ImagePassIndex], imageOutput, frame);
        imageDirty = false;
        captureValid[ImagePassIndex] = true;
    }
    return advance;
}

bool ImageRenderer::submitSound(const std::uint64_t firstSample, const ImageFrame& frame, std::string& error)
{
    error.clear();
    // GLSL ES int is signed 32-bit. Reject a block crossing its limit rather than wrap samp.
    if (firstSample > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) - (Audio::framesPerBlock - 1))
    {
        error = "Sound sample index exceeds GLSL int range";
        return false;
    }
    if (!passes[SoundPassIndex].program)
    {
        error = "Sound pass is not enabled";
        return false;
    }
    auto index = soundSlots.size();
    for (std::size_t i = 0; i < soundSlots.size(); ++i)
        if (!soundSlots[i].fence && !soundSlots[i].unusable)
        {
            index = i;
            break;
        }
    if (index == soundSlots.size())
    {
        if (std::ranges::all_of(soundSlots, [](const auto& slot) { return slot.unusable; }))
            error = "Sound readback resources unavailable";
        return false;
    }
    auto& slot = soundSlots[index];
    GLint read = 0, draw = 0, pack = 0, alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0, swap = 0;
    GLint viewport[4] {};
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
    glGetIntegerv(GL_PACK_SWAP_BYTES, &swap);
    drawPass(passes[SoundPassIndex], slot.texture, frame, -1, slot.framebuffer, static_cast<int>(firstSample));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, slot.framebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
    glReadPixels(0, 0, Audio::textureWidth, Audio::textureHeight, GL_RG, GL_FLOAT, nullptr);
    const auto readError = glGetError();
    if (readError == GL_NO_ERROR)
        slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (readError != GL_NO_ERROR || !slot.fence)
    {
        error = "Sound readback submission failed";
        // A prior error does not prove that the transfer was rejected; without a fence,
        // this slot cannot safely be reused.
        slot.unusable = true;
    }
    else
    {
        slot.firstSample = firstSample;
        slot.generation = soundGeneration;
        soundPending.emplace_back(index);
        glFlush();
    }
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
    glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
    glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
    glPixelStorei(GL_PACK_SWAP_BYTES, swap);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(pack));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw));
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return error.empty();
}

bool ImageRenderer::pollSound(SoundBlock& block, std::string& error)
{
    error.clear();
    while (!soundPending.empty())
    {
        auto& slot = soundSlots[soundPending.front()];
        const auto status = glClientWaitSync(static_cast<GLsync>(slot.fence), 0, 0);
        if (status == GL_TIMEOUT_EXPIRED)
            return false;
        soundPending.pop_front();
        glDeleteSync(static_cast<GLsync>(slot.fence));
        slot.fence = nullptr;
        if (status == GL_WAIT_FAILED)
        {
            slot.unusable = true;
            error = "Sound readback fence failed";
            return false;
        }
        if (slot.generation != soundGeneration)
            continue;
        GLint previous = 0;
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.buffer);
        const auto* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, Audio::blockBytes, GL_MAP_READ_BIT);
        if (data)
            std::memcpy(block.samples.data(), data, Audio::blockBytes);
        const auto valid = data && glUnmapBuffer(GL_PIXEL_PACK_BUFFER) == GL_TRUE;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(previous));
        if (!valid)
        {
            error = "Sound readback map failed";
            return false;
        }
        block.firstSample = slot.firstSample;
        block.generation = slot.generation;
        block.frameCount = Audio::framesPerBlock;
        for (auto& sample : block.samples)
            sample = std::isfinite(sample) ? std::clamp(sample, -1.0f, 1.0f) : 0.0f;
        return true;
    }
    return false;
}

void ImageRenderer::resetSound()
{
    ++soundGeneration;
}

std::size_t ImageRenderer::getSoundOccupiedSlots() const
{
    return static_cast<std::size_t>(std::ranges::count_if(soundSlots,
        [](const auto& slot) { return slot.fence || slot.unusable; }));
}

std::size_t ImageRenderer::getSoundUsableSlots() const
{
    return static_cast<std::size_t>(std::ranges::count_if(soundSlots,
        [](const auto& slot) { return !slot.unusable; }));
}

void ImageRenderer::restart()
{
    resetGpuFrameTimes();
    resetPending = true;
    resetSound();
    captureValid.fill(false);
}

std::vector<std::size_t> ImageRenderer::getInternalBinarySizes() const
{
    std::vector<std::size_t> sizes;
    sizes.reserve(passes.size());
    for (const auto& pass : passes)
    {
        if (!pass.program)
            continue;
        GLint size = 0;
        glGetProgramiv(pass.program, GL_PROGRAM_BINARY_LENGTH, &size);
        sizes.push_back(static_cast<std::size_t>(std::max(0, size)));
    }
    return sizes;
}

unsigned ImageRenderer::getTexture() const
{
    return passes[ImagePassIndex].program && targetWidth > 0 ? imageOutput : 0;
}

unsigned ImageRenderer::getBufferTexture(const int index) const
{
    if (index < 0 || index >= 4 || !targetWidth || !passes[index].program)
        return 0;
    const auto& buffer = buffers[index];
    return buffer.textures[buffer.current];
}

bool ImageRenderer::capture(
    const CaptureTarget target, const double scale, CapturedImage& result, std::string& error)
{
    result = {};
    error.clear();
    const auto value = static_cast<int>(target);
    if (value < 0 || value > 4)
    {
        error = "Unknown capture target";
        return false;
    }
    if (!std::isfinite(scale) || scale <= 0.0 || scale > 1.0)
    {
        error = "Capture scale must be finite and in (0, 1]";
        return false;
    }
    const auto index = value == 0 ? ImagePassIndex : value - 1;
    if (!passes[index].program || !captureValid[index] || targetWidth <= 0 || targetHeight <= 0)
    {
        error = "Capture target is disabled or has not been rendered";
        return false;
    }
    const auto width = std::max(1, static_cast<int>(std::floor(targetWidth * scale)));
    const auto height = std::max(1, static_cast<int>(std::floor(targetHeight * scale)));
    const auto rowSize = static_cast<std::size_t>(width) * 4;
    if (rowSize / 4 != static_cast<std::size_t>(width) ||
        static_cast<std::size_t>(height) > std::numeric_limits<std::size_t>::max() / rowSize)
    {
        error = "Capture dimensions are too large";
        return false;
    }
    struct State
    {
        GLint read = 0, draw = 0, texture = 0, packBuffer = 0, unpackBuffer = 0;
        GLint alignment = 0, rowLength = 0, skipPixels = 0, skipRows = 0;
        GLboolean scissor = GL_FALSE, srgb = GL_FALSE;
        State()
        {
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
            glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
            glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
            glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
            glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
            glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
            scissor = glIsEnabled(GL_SCISSOR_TEST);
            srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
        }
        ~State()
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw));
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpackBuffer));
            glPixelStorei(GL_PACK_ALIGNMENT, alignment);
            glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
            glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
            glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
            if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
            if (srgb) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
        }
    } state;
    while (glGetError() != GL_NO_ERROR) {}
    if (!captureReadFramebuffer) glGenFramebuffers(1, &captureReadFramebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, captureReadFramebuffer);
    const auto source = index == 4 ? imageOutput : buffers[index].textures[buffers[index].current];
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        error = "Capture source framebuffer is incomplete";
        return false;
    }
    if (scale < 1.0)
    {
        if (!captureDrawFramebuffer) glGenFramebuffers(1, &captureDrawFramebuffer);
        if (!captureTexture) glGenTextures(1, &captureTexture);
        glBindTexture(GL_TEXTURE_2D, captureTexture);
        if (width != captureWidth || height != captureHeight)
        {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            captureWidth = width;
            captureHeight = height;
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, captureDrawFramebuffer);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, captureTexture, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE || glGetError() != GL_NO_ERROR)
        {
            captureWidth = captureHeight = 0;
            error = "Cannot create reduced capture target";
            return false;
        }
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glBlitFramebuffer(0, 0, targetWidth, targetHeight, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, captureDrawFramebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    std::vector<unsigned char> pixels;
    try
    {
        pixels.resize(rowSize * static_cast<std::size_t>(height));
    }
    catch (const std::bad_alloc&)
    {
        error = "Cannot allocate capture pixels";
        return false;
    }
    catch (const std::length_error&)
    {
        error = "Capture dimensions are too large";
        return false;
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (glGetError() != GL_NO_ERROR)
    {
        error = "OpenGL capture readback failed";
        return false;
    }
    for (int y = 0; y < height / 2; ++y)
    {
        const auto top = pixels.begin() + static_cast<std::size_t>(y) * rowSize;
        const auto bottom = pixels.begin() + static_cast<std::size_t>(height - 1 - y) * rowSize;
        std::swap_ranges(top, top + rowSize, bottom);
    }
    for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    result = {width, height, std::move(pixels)};
    return true;
}

} // namespace Ftoy::Render
