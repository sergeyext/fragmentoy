#include <algorithm>

#include <gtest/gtest.h>
#include <spirv-tools/libspirv.hpp>

#include "Render/ShaderPreparation.hpp"


using namespace Ftoy::Render;

static ShaderPreparationInput input()
{
    ShaderPreparationInput value;
    value.limits = {
        .fragmentUniformComponents = 4096,
        .textureImageUnits = 32,
        .combinedTextureImageUnits = 192,
        .drawBuffers = 8,
        .vertexUniformComponents = 4096,
        .vertexTextureImageUnits = 32,
        .vertexAttribs = 16,
        .varyingFloats = 60,
        .fragmentInputComponents = 128,
        .vertexOutputComponents = 128,
        .minProgramTexelOffset = -8,
        .maxProgramTexelOffset = 7,
        .fragmentImageUniforms = 8,
        .fragmentAtomicCounters = 8,
        .samples = 4
    };
    value.samplers = { "sampler2D", "sampler3D", "samplerCube", "sampler2D" };
    value.common = "float brightness() { return 0.5; }";
    value.source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(brightness() + iTime); }";
    return value;
}

TEST(ShaderPreparation, PreparesCompleteSourceAndReflection)
{
    const auto result = prepareShader(input());
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_TRUE(result.spirv.empty());
    EXPECT_NE(result.source.find("#version 430"), std::string::npos);
    EXPECT_NE(result.source.find("layout(location = 1)"), std::string::npos);
    EXPECT_TRUE(result.uniformNames.contains("iTime"));
    EXPECT_TRUE(result.uniformNames.contains("iChannel1"));
}

TEST(ShaderPreparation, ReportsAuthoredSourceError)
{
    auto value = input();
    value.source = "void mainImage(out vec4 c, in vec2 p) { invalid; }";
    const auto result = prepareShader(value);
    EXPECT_FALSE(result.error.empty());
    ASSERT_FALSE(result.diagnostics.empty());
    EXPECT_EQ(result.diagnostics.front().source, ShaderSource::Image);
    EXPECT_EQ(result.diagnostics.front().line, 1u);
}

TEST(ShaderPreparation, InternalUniformNameAvoidsAuthoredCollisions)
{
    auto value = input();
    value.passSource = ShaderSource::CubeA;
    value.common = "float fragmentoyCubeFace = 1.0;";
    value.source = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { c = vec4(d, 1.0); }";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyCubeFace_");
    EXPECT_TRUE(result.uniformNames.contains(result.internalName));
}

TEST(ShaderPreparation, SupportsInternalPassWrappers)
{
    auto value = input();
    value.passSource = ShaderSource::VolumeA;
    value.source = "void mainVolume(out vec4 c, in vec3 p) { c = vec4(p, 1.0); }";
    auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyVolumeLayer");

    value.passSource = ShaderSource::Sound;
    value.source = "vec2 mainSound(int samp, float time) { return vec2(time); }";
    result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.internalName, "fragmentoyFirstSample");
}

TEST(ShaderPreparation, ReportsCommonErrors)
{
    auto value = input();
    value.common = "float brightness() { return missing; }";
    const auto result = prepareShader(value);
    ASSERT_FALSE(result.diagnostics.empty());
    EXPECT_EQ(result.diagnostics.front().source, ShaderSource::Common);
}

TEST(ShaderPreparation, SpirvHasManagedLocationsAndReservesAbsentUniforms)
{
    auto value = input();
    value.spirv = true;
    value.source = "uniform float custom; void mainImage(out vec4 c, in vec2 p) "
                   "{ c = vec4(custom + iTime + iChannelTime[1]); }";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    ASSERT_FALSE(result.spirv.empty());
    EXPECT_EQ(result.spirv[0], 0x07230203u);
    EXPECT_FALSE(result.angleSource.empty());
    EXPECT_FALSE(result.source.empty());
    const auto mappedTime = result.uniformNames.at("iTime");
    const auto mappedCustom = result.uniformNames.at("custom");
    const auto findUniform = [&](const std::string& name)
    {
        return std::ranges::find_if(result.uniforms, [&](const auto& uniform)
        {
            return uniform.name == name;
        });
    };
    const auto time = findUniform(mappedTime);
    const auto custom = findUniform(mappedCustom);
    ASSERT_NE(time, result.uniforms.end());
    ASSERT_NE(custom, result.uniforms.end());
    EXPECT_EQ(time->location, 1);
    EXPECT_GE(custom->location, 21);
}

TEST(ShaderPreparation, RetainsValidRawAndOptimizedModulesAndDisassemblies)
{
    auto value = input();
    value.spirv = true;
    value.spirvOptimization = SpirvOptimization::Performance;
    const auto fragment = prepareShader(value);
    const auto vertex = prepareVertexSpirv(value.limits);
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    for (const auto* shader : { &vertex, &fragment })
    {
        ASSERT_TRUE(shader->error.empty()) << shader->error;
        ASSERT_FALSE(shader->source.empty());
        ASSERT_FALSE(shader->rawSpirv.empty());
        ASSERT_FALSE(shader->spirv.empty());
        EXPECT_TRUE(tools.Validate(shader->rawSpirv));
        EXPECT_TRUE(tools.Validate(shader->spirv));
        std::string raw;
        std::string optimized;
        ASSERT_TRUE(tools.Disassemble(shader->rawSpirv, &raw));
        ASSERT_TRUE(tools.Disassemble(shader->spirv, &optimized));
        EXPECT_EQ(shader->rawDisassembly, raw);
        EXPECT_EQ(shader->optimizedDisassembly, optimized);
    }
    EXPECT_NE(fragment.angleSource, fragment.source);
    EXPECT_NE(fragment.rawSpirv, fragment.spirv);
}

TEST(ShaderPreparation, SpirvSharesDynamicallyIndexedConstantArrays)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
const int table[8] = int[8](11, 23, 37, 41, 53, 67, 79, 83);
int readTable(int index) { return table[index & 7]; }
void mainImage(out vec4 c, in vec2 p)
{
    c = vec4(float(readTable(int(p.x))), float(table[int(p.y) & 7]), 0.0, 1.0);
}
)";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    ASSERT_TRUE(tools.Validate(result.rawSpirv));
    ASSERT_TRUE(tools.Validate(result.spirv));

    for (const auto* assembly : { &result.rawDisassembly, &result.optimizedDisassembly })
    {
        const std::string variable = "%constant_indexable = OpVariable ";
        const auto declaration = assembly->find(variable);
        ASSERT_NE(declaration, std::string::npos) << *assembly;
        const auto line = assembly->substr(declaration, assembly->find('\n', declaration) - declaration);
        EXPECT_NE(line.find(" Private "), std::string::npos) << line;
        EXPECT_EQ(assembly->find("OpStore %constant_indexable "), std::string::npos);
        EXPECT_EQ(assembly->find("OpStore %indexable"), std::string::npos);
        EXPECT_EQ(assembly->find("%constant_indexable_0 = OpVariable "), std::string::npos);
        const auto first = assembly->find(" %constant_indexable ", declaration + line.size());
        ASSERT_NE(first, std::string::npos);
        EXPECT_NE(assembly->find(" %constant_indexable ", first + 1), std::string::npos);
    }
}

TEST(ShaderPreparation, SpirvOptimizationPreservesSharedFunctionsAndLoops)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
const float table[8] = float[8](0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8);
float sampleTable(int index, int count)
{
    float sum = 0.0;
    for (int i = 0; i < count; ++i)
        sum += table[(index + i) & 7];
    return sum;
}
void mainImage(out vec4 c, in vec2 p)
{
    int count = clamp(iFrame, 1, 4);
    c = vec4(sampleTable(int(p.x), count), sampleTable(int(p.y), count), 0.0, 1.0);
}
)";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    ASSERT_TRUE(tools.Validate(result.rawSpirv));
    ASSERT_TRUE(tools.Validate(result.spirv));

    const auto countOpcode = [](const std::string& assembly, const std::string& opcode)
    {
        std::size_t count = 0;
        for (auto offset = assembly.find(opcode); offset != std::string::npos;
             offset = assembly.find(opcode, offset + opcode.size()))
            ++count;
        return count;
    };
    const auto rawCalls = countOpcode(result.rawDisassembly, "OpFunctionCall ");
    const auto rawLoops = countOpcode(result.rawDisassembly, "OpLoopMerge ");
    ASSERT_GE(rawCalls, 2u);
    ASSERT_EQ(rawLoops, 1u);
    EXPECT_EQ(countOpcode(result.optimizedDisassembly, "OpFunctionCall "), rawCalls);
    EXPECT_EQ(countOpcode(result.optimizedDisassembly, "OpLoopMerge "), rawLoops);
    EXPECT_LT(result.spirv.size(), result.rawSpirv.size());
}

TEST(ShaderPreparation, SpirvOptimizationProfilesSelectDifferentPipelines)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
float twice(float x) { return x * 2.0; }
void mainImage(out vec4 c, in vec2 p) { c = vec4(twice(p.x), twice(p.y), iTime, 1.0); }
)";
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    EXPECT_EQ(value.spirvOptimization, SpirvOptimization::Conservative);
    for (const auto profile : { SpirvOptimization::Conservative, SpirvOptimization::Performance,
                                SpirvOptimization::Size })
    {
        value.spirvOptimization = profile;
        const auto fragment = prepareShader(value);
        const auto vertex = prepareVertexSpirv(value.limits, profile);
        ASSERT_TRUE(fragment.error.empty()) << fragment.error;
        ASSERT_TRUE(vertex.error.empty()) << vertex.error;
        EXPECT_TRUE(tools.Validate(fragment.spirv));
        EXPECT_TRUE(tools.Validate(vertex.spirv));
        EXPECT_NE(fragment.rawDisassembly.find("OpFunctionCall "), std::string::npos);
        EXPECT_EQ(fragment.optimizedDisassembly.find("OpFunctionCall ") != std::string::npos,
            profile == SpirvOptimization::Conservative);
    }
}

TEST(ShaderPreparation, DontInlinePreservesCallsInAllSpirvOptimizationProfiles)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
float twice(float x) { return x * 2.0; }
void mainImage(out vec4 c, in vec2 p) { c = vec4(twice(p.x), twice(p.y), iTime, 1.0); }
)";
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    EXPECT_FALSE(value.spirvDontInline);
    for (const auto profile : { SpirvOptimization::Conservative, SpirvOptimization::Performance,
                                SpirvOptimization::Size })
    {
        value.spirvOptimization = profile;
        value.spirvDontInline = false;
        const auto normal = prepareShader(value);
        ASSERT_TRUE(normal.error.empty()) << normal.error;
        EXPECT_EQ(normal.optimizedDisassembly.find(" DontInline "), std::string::npos);

        value.spirvDontInline = true;
        const auto marked = prepareShader(value);
        ASSERT_TRUE(marked.error.empty()) << marked.error;
        EXPECT_EQ(marked.rawSpirv, normal.rawSpirv);
        EXPECT_TRUE(tools.Validate(marked.spirv));
        EXPECT_NE(marked.optimizedDisassembly.find("OpFunctionCall "), std::string::npos);
        EXPECT_NE(marked.optimizedDisassembly.find(" DontInline "), std::string::npos);
        EXPECT_NE(marked.optimizedDisassembly.find("%main = OpFunction %void None "), std::string::npos);

        const auto vertex = prepareVertexSpirv(value.limits, profile, true);
        ASSERT_TRUE(vertex.error.empty()) << vertex.error;
        EXPECT_TRUE(tools.Validate(vertex.spirv));
        EXPECT_NE(vertex.optimizedDisassembly.find("%main = OpFunction %void None "), std::string::npos);
    }
    value.spirv = false;
    const auto glsl = prepareShader(value);
    ASSERT_TRUE(glsl.error.empty()) << glsl.error;
    EXPECT_TRUE(glsl.rawSpirv.empty());
    EXPECT_TRUE(glsl.spirv.empty());
}

TEST(ShaderPreparation, DontInlineIsRestoredBeforeFinalValidation)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
float twice(float x) { return x * 2.0; }
void mainImage(out vec4 c, in vec2 p) { c = vec4(twice(p.x), twice(p.y), iTime, 1.0); }
)";
    const auto original = prepareShader(value);
    ASSERT_TRUE(original.error.empty()) << original.error;
    ASSERT_EQ(original.rawDisassembly.find(" DontInline "), std::string::npos);

    value.spirvDontInline = true;
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    SpirvToolOverrides overrides;
    overrides.optimize = [&](const auto& marked, auto& output, auto&)
    {
        std::string assembly;
        EXPECT_TRUE(tools.Disassemble(marked, &assembly));
        EXPECT_NE(assembly.find(" DontInline "), std::string::npos);
        // Simulate an optimizer stripping all DontInline flags.
        output = original.rawSpirv;
        return true;
    };
    auto validationCalls = 0;
    overrides.validate = [&](const auto& words, auto&)
    {
        if (++validationCalls == 2)
        {
            std::string assembly;
            EXPECT_TRUE(tools.Disassemble(words, &assembly));
            EXPECT_NE(assembly.find(" DontInline "), std::string::npos);
            EXPECT_NE(assembly.find("%main = OpFunction %void None "), std::string::npos);
        }
        return tools.Validate(words);
    };
    const auto result = prepareShaderWithTools(value, overrides);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(validationCalls, 2);
    EXPECT_EQ(result.rawSpirv, original.rawSpirv);
    EXPECT_NE(result.optimizedDisassembly.find(" DontInline "), std::string::npos);

    overrides.validate = {};
    overrides.optimize = [&](const auto&, auto& output, auto&)
    {
        output = original.rawSpirv;
        output[5] = 0; // Invalid instruction word count.
        return true;
    };
    const auto malformed = prepareShaderWithTools(value, overrides);
    EXPECT_EQ(malformed.errorStage, "optimized SPIR-V validation");
    EXPECT_FALSE(malformed.error.empty());
}

TEST(ShaderPreparation, DontUnrollWorksWithEveryProfileAndDontInline)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
float accumulate(int count, float x)
{
    float sum = 0.0;
    for (int i = 0; i < count; ++i)
        sum += sin(x + float(i));
    return sum;
}
void mainImage(out vec4 c, in vec2 p)
{
    c = vec4(accumulate(clamp(iFrame, 1, 8), p.x), 0.0, 0.0, 1.0);
}
)";
    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    EXPECT_FALSE(value.spirvDontUnroll);
    for (const auto profile : { SpirvOptimization::Conservative, SpirvOptimization::Performance,
                                SpirvOptimization::Size })
    {
        value.spirvOptimization = profile;
        for (const bool dontInline : {false, true})
        {
            value.spirvDontInline = dontInline;
            value.spirvDontUnroll = true;
            const auto result = prepareShader(value);
            ASSERT_TRUE(result.error.empty()) << result.error;
            EXPECT_TRUE(tools.Validate(result.spirv));
            EXPECT_EQ(result.rawDisassembly.find("DontUnroll"), std::string::npos);
            EXPECT_NE(result.optimizedDisassembly.find("OpLoopMerge "), std::string::npos);
            EXPECT_NE(result.optimizedDisassembly.find("DontUnroll"), std::string::npos);
            EXPECT_EQ(result.optimizedDisassembly.find(" DontInline ") != std::string::npos, dontInline);
            const auto vertex = prepareVertexSpirv(value.limits, profile, dontInline, true);
            ASSERT_TRUE(vertex.error.empty()) << vertex.error;
            EXPECT_TRUE(tools.Validate(vertex.spirv));
        }
    }

    // Strip both hints in a fake optimizer, then check that final validation
    // and the driver-bound module see the restored flags.
    const auto original = prepareShader(value);
    ASSERT_TRUE(original.error.empty()) << original.error;
    SpirvToolOverrides overrides;
    overrides.optimize = [&](const auto& marked, auto& output, auto&)
    {
        std::string assembly;
        EXPECT_TRUE(tools.Disassemble(marked, &assembly));
        EXPECT_NE(assembly.find("DontUnroll"), std::string::npos);
        EXPECT_NE(assembly.find(" DontInline "), std::string::npos);
        output = original.rawSpirv;
        return true;
    };
    int validations = 0;
    overrides.validate = [&](const auto& words, auto&)
    {
        if (++validations == 2)
        {
            std::string assembly;
            EXPECT_TRUE(tools.Disassemble(words, &assembly));
            EXPECT_NE(assembly.find("DontUnroll"), std::string::npos);
            EXPECT_NE(assembly.find(" DontInline "), std::string::npos);
        }
        return tools.Validate(words);
    };
    const auto restored = prepareShaderWithTools(value, overrides);
    ASSERT_TRUE(restored.error.empty()) << restored.error;
    EXPECT_EQ(validations, 2);
    EXPECT_NE(restored.optimizedDisassembly.find("DontUnroll"), std::string::npos);
    EXPECT_NE(restored.optimizedDisassembly.find(" DontInline "), std::string::npos);
    value.spirv = false;
    const auto glsl = prepareShader(value);
    ASSERT_TRUE(glsl.error.empty()) << glsl.error;
    EXPECT_TRUE(glsl.spirv.empty());
}

TEST(ShaderPreparation, ToolFailuresRetainEarlierArtifactsAndDiagnostics)
{
    auto value = input();
    value.spirv = true;
    SpirvToolOverrides overrides;
    overrides.validate = [](const auto&, auto& diagnostic)
    {
        diagnostic = "injected validation error";
        return false;
    };
    auto result = prepareShaderWithTools(value, overrides);
    EXPECT_EQ(result.errorStage, "raw SPIR-V validation");
    EXPECT_EQ(result.error, "injected validation error");
    EXPECT_FALSE(result.source.empty());
    EXPECT_FALSE(result.rawSpirv.empty());
    EXPECT_FALSE(result.rawDisassembly.empty());
    EXPECT_TRUE(result.spirv.empty());

    overrides.validate = {};
    overrides.optimize = [](const auto& raw, auto& output, auto& diagnostic)
    {
        output = raw;
        diagnostic = "injected optimization error";
        return false;
    };
    result = prepareShaderWithTools(value, overrides);
    EXPECT_EQ(result.errorStage, "SPIR-V optimization");
    EXPECT_EQ(result.error, "injected optimization error");
    EXPECT_FALSE(result.rawDisassembly.empty());
    EXPECT_FALSE(result.spirv.empty());
    EXPECT_FALSE(result.optimizedDisassembly.empty());

    auto calls = 0;
    overrides.optimize = {};
    overrides.validate = [&](const auto&, auto& diagnostic)
    {
        if (++calls == 1)
            return true;
        diagnostic = "injected optimized validation error";
        return false;
    };
    result = prepareShaderWithTools(value, overrides);
    EXPECT_EQ(result.errorStage, "optimized SPIR-V validation");
    EXPECT_EQ(result.error, "injected optimized validation error");
    EXPECT_FALSE(result.rawDisassembly.empty());
    EXPECT_FALSE(result.optimizedDisassembly.empty());

    calls = 0;
    value.spirv = false;
    result = prepareShaderWithTools(value, overrides);
    EXPECT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(calls, 0);
}

TEST(ShaderPreparation, GeneratesSpirvForInternalStages)
{
    const auto vertex = prepareVertexSpirv(input().limits);
    ASSERT_TRUE(vertex.error.empty()) << vertex.error;
    ASSERT_FALSE(vertex.spirv.empty());
    EXPECT_EQ(vertex.spirv[0], 0x07230203u);
    auto value = input();
    value.spirv = true;
    for (const auto pass : { ShaderSource::BufferA, ShaderSource::BufferB, ShaderSource::BufferC,
                             ShaderSource::BufferD, ShaderSource::Image })
    {
        value.passSource = pass;
        const auto prepared = prepareShader(value);
        EXPECT_TRUE(prepared.error.empty()) << prepared.error;
        EXPECT_FALSE(prepared.spirv.empty());
    }
    value.passSource = ShaderSource::CubeA;
    value.source = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { c = vec4(d, 1.0); }";
    auto cube = prepareShader(value);
    EXPECT_TRUE(cube.error.empty()) << cube.error;
    EXPECT_FALSE(cube.spirv.empty());
    value.passSource = ShaderSource::VolumeA;
    value.source = "void mainVolume(out vec4 c, in vec3 p) { c = vec4(p, 1.0); }";
    auto volume = prepareShader(value);
    EXPECT_TRUE(volume.error.empty()) << volume.error;
    EXPECT_FALSE(volume.spirv.empty());
    value.passSource = ShaderSource::Sound;
    value.source = "vec2 mainSound(int samp, float time) { return vec2(time); }";
    auto sound = prepareShader(value);
    EXPECT_TRUE(sound.error.empty()) << sound.error;
    EXPECT_FALSE(sound.spirv.empty());
}

TEST(ShaderPreparation, SpirvSupportsUserArraysStructsAndSamplerTypes)
{
    auto value = input();
    value.spirv = true;
    value.source = R"(
struct Custom { vec3 tint; float gain; };
uniform Custom custom[2];
void mainImage(out vec4 c, in vec2 p) {
    c = texture(iChannel0, p) + texture(iChannel1, vec3(p, 0.5)) +
        texture(iChannel2, vec3(p, 1.0)) + vec4(custom[1].tint * custom[0].gain, iChannelTime[1]);
}
)";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    ASSERT_GE(result.spirv.size(), 2u);
    EXPECT_EQ(result.spirv[1], 0x00010000u);
    auto foundCustom = false;
    for (const auto& uniform : result.uniforms)
    {
        if (uniform.name.starts_with(result.uniformNames.at("custom")))
        {
            foundCustom = true;
            EXPECT_GE(uniform.location, 21) << uniform.name;
        }
    }
    EXPECT_TRUE(foundCustom);
    constexpr std::array expectedTypes { 0x8B5E, 0x8B5F, 0x8B60 };
    for (auto slot = 0; slot < 3; ++slot)
    {
        const auto mapped = result.uniformNames.at("iChannel" + std::to_string(slot));
        const auto found = std::ranges::find_if(result.uniforms, [&](const auto& uniform)
        {
            return uniform.name == mapped;
        });
        ASSERT_NE(found, result.uniforms.end()) << mapped;
        EXPECT_EQ(found->type, expectedTypes[slot]);
        EXPECT_EQ(found->location, 16 + slot);
    }
}

TEST(ShaderPreparation, SpirvUsesCapturedFragmentUniformLimits)
{
    auto value = input();
    value.spirv = true;
    value.limits.fragmentUniformComponents = 8192;
    value.source = R"(
uniform vec4 manyValues[1025];
void mainImage(out vec4 c, in vec2 p) { c = manyValues[1024]; }
)";
    const auto result = prepareShader(value);
    ASSERT_TRUE(result.error.empty()) << result.error;
    EXPECT_FALSE(result.spirv.empty());
}

TEST(ShaderPreparation, SpirvUsesCapturedTexelOffsetLimits)
{
    auto value = input();
    value.spirv = true;
    value.source = "void mainImage(out vec4 c, in vec2 p) "
                   "{ c = textureOffset(iChannel0, p, ivec2(-2, 2)); }";
    const auto valid = prepareShader(value);
    ASSERT_TRUE(valid.error.empty()) << valid.error;
    ASSERT_FALSE(valid.spirv.empty());

    value.limits.minProgramTexelOffset = -1;
    auto invalid = prepareShader(value);
    EXPECT_EQ(invalid.errorStage, "glslang") << invalid.error;
    EXPECT_FALSE(invalid.error.empty());
    EXPECT_TRUE(invalid.spirv.empty());
    EXPECT_FALSE(invalid.angleSource.empty());
    EXPECT_FALSE(invalid.source.empty());

    value.limits.minProgramTexelOffset = -8;
    value.limits.maxProgramTexelOffset = 1;
    invalid = prepareShader(value);
    EXPECT_EQ(invalid.errorStage, "glslang") << invalid.error;
    EXPECT_FALSE(invalid.error.empty());
    EXPECT_TRUE(invalid.spirv.empty());
}
