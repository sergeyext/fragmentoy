#include <algorithm>
#include <charconv>
#include <regex>
#include <sstream>
#include <utility>

#include <GLES3/gl3.h>
#include <GLSLANG/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>
#include <SPIRV/spirv.hpp11>
#include <spirv-tools/libspirv.hpp>
#include <spirv-tools/optimizer.hpp>

#include "Audio/AudioConfig.hpp"
#include "Render/ExplicitUniformLocations.hpp"
#include "Render/FullscreenVertexShader.hpp"
#include "Render/UniformLocations.hpp"

#include "ShaderPreparation.hpp"


namespace Ftoy::Render
{
void appendShaderDiagnostics(
    const std::string& log,
    const ShaderSource passSource,
    const std::string& common,
    const std::string& pass,
    std::vector<ShaderDiagnostic>& diagnostics)
{
    // Drivers use several formats for the source-string number and line.
    static const std::regex colonFormat(
        R"(^\s*(?:ERROR\s*:\s*)?([0-9]+):([0-9]+)(?:\(([0-9]+)\))?\s*:\s*)",
        std::regex::icase);
    static const std::regex parenthesisFormat(
        R"(^\s*([0-9]+)\(([0-9]+)\)\s*:\s*)", std::regex::icase);
    static const std::regex warning(R"(^\s*warning\b)", std::regex::icase);
    auto lines = std::istringstream(log);
    std::string line;
    while (std::getline(lines, line))
    {
        std::smatch match;
        const auto prefix = line.substr(0, 256);
        if (!std::regex_search(prefix, match, colonFormat) && !std::regex_search(prefix, match, parenthesisFormat))
            continue;
        const auto sourceText = match[1].str();
        const auto lineText = match[2].str();
        auto sourceId = 0u;
        std::size_t sourceLine = 0;
        std::size_t sourceColumn = 0;
        const auto sourceResult = std::from_chars(sourceText.data(), sourceText.data() + sourceText.size(), sourceId);
        const auto lineResult = std::from_chars(lineText.data(), lineText.data() + lineText.size(), sourceLine);
        if (match.size() > 3 && match[3].matched)
        {
            const auto columnText = match[3].str();
            const auto columnResult = std::from_chars(
                columnText.data(), columnText.data() + columnText.size(), sourceColumn);
            if (columnResult.ec != std::errc{})
                sourceColumn = 0;
        }
        auto message = line.substr(static_cast<std::size_t>(match.length()));
        if (sourceResult.ec != std::errc{} || lineResult.ec != std::errc{} || sourceLine == 0 ||
            std::regex_search(message, warning))
            continue;
        if (sourceId == 3 && (passSource == ShaderSource::CubeA || passSource == ShaderSource::Sound ||
                              passSource == ShaderSource::VolumeA))
        {
            // A parser may discover an unfinished authored statement at the wrapper boundary.
            // The wrapper's line is not an authored location, so identify the approximation.
            const auto last = pass.find_last_not_of(" \t\r\n");
            if (last == std::string::npos)
                continue;
            const auto lineNumber = static_cast<std::size_t>(std::count(pass.begin(), pass.begin() + last, '\n')) + 1;
            diagnostics.emplace_back(passSource, lineNumber,
                "Generated wrapper error (approximate location): " + message, 0);
            continue;
        }
        if (sourceId != 1 && sourceId != 2)
            continue;
        const auto& authored = sourceId == 1 ? common : pass;
        const auto lineCount = static_cast<std::size_t>(std::ranges::count(authored, '\n')) + 1;
        if (sourceLine > lineCount)
            continue;
        const auto source = sourceId == 1 ? ShaderSource::Common : passSource;
        diagnostics.emplace_back(source, sourceLine, std::move(message), sourceColumn);
    }
}

static bool translateFragmentShader(const std::string& source, std::string& translated,
    std::map<std::string, std::string>& uniformNames, std::string& error, const ShaderLimits& limits)
{
    if (!sh::Initialize())
    {
        error = "ANGLE initialization failed";
        return false;
    }
    struct AngleLifetime
    {
        ~AngleLifetime() { sh::Finalize(); }
    } lifetime;
    ShBuiltInResources resources;
    sh::InitBuiltInResources(&resources);
    resources.MaxFragmentUniformVectors = limits.fragmentUniformComponents / 4;
    resources.MaxTextureImageUnits = limits.textureImageUnits;
    resources.MaxCombinedTextureImageUnits = limits.combinedTextureImageUnits;
    resources.MaxDrawBuffers = limits.drawBuffers;
    const auto compiler = sh::ConstructCompiler(GL_FRAGMENT_SHADER, SH_GLES3_SPEC, SH_GLSL_430_CORE_OUTPUT, &resources);
    if (!compiler)
    {
        error = "ANGLE compiler initialization failed";
        return false;
    }
    struct CompilerLifetime
    {
        ShHandle handle;
        ~CompilerLifetime() { sh::Destruct(handle); }
    } compilerLifetime{compiler};
    ShCompileOptions options;
    options.objectCode = true;
    options.initializeUninitializedLocals = true;
    const char* text = source.c_str();
    if (!sh::Compile(compiler, &text, 1, options))
    {
        error = sh::GetInfoLog(compiler);
        if (error.empty())
            error = "ANGLE shader compilation failed without a diagnostic";
        return false;
    }
    translated = sh::GetObjectCode(compiler);
    const auto* uniforms = sh::GetUniforms(compiler);
    if (!uniforms)
    {
        error = "ANGLE did not provide uniform reflection";
        return false;
    }
    for (const auto& uniform : *uniforms)
        uniformNames.emplace(uniform.name, uniform.mappedName);
    return true;
}


// Preserve unrelated control bits and leave entry points alone.
// Check instruction bounds because optimizer output has not yet been validated.
static bool markSpirvControls(std::vector<std::uint32_t>& words, const bool dontInline, const bool dontUnroll)
{
    constexpr std::size_t headerWords = 5;
    constexpr auto entryPoint = static_cast<std::uint32_t>(spv::Op::OpEntryPoint);
    constexpr auto function = static_cast<std::uint32_t>(spv::Op::OpFunction);
    constexpr auto loopMerge = static_cast<std::uint32_t>(spv::Op::OpLoopMerge);
    constexpr auto inlineMask = static_cast<std::uint32_t>(spv::FunctionControlMask::Inline);
    constexpr auto dontInlineMask = static_cast<std::uint32_t>(spv::FunctionControlMask::DontInline);
    constexpr auto unrollMask = static_cast<std::uint32_t>(spv::LoopControlMask::Unroll);
    constexpr auto dontUnrollMask = static_cast<std::uint32_t>(spv::LoopControlMask::DontUnroll);

    if (words.size() < headerWords)
        return false;

    std::vector<std::uint32_t> entryPoints;
    // Entry point declarations precede all function definitions in SPIR-V.
    for (auto offset = headerWords; offset < words.size();)
    {
        const auto instruction = words[offset];
        const auto count = instruction >> spv::WordCountShift;
        const auto opcode = instruction & spv::OpCodeMask;
        if (count == 0 || count > words.size() - offset ||
            (opcode == entryPoint && count < 3) || (opcode == function && count < 5) ||
            (opcode == loopMerge && count < 4))
            return false;
        if (dontInline && opcode == entryPoint)
            entryPoints.push_back(words[offset + 2]);
        else if (dontInline && opcode == function &&
                 std::ranges::find(entryPoints, words[offset + 2]) == entryPoints.end())
            words[offset + 3] = (words[offset + 3] & ~inlineMask) | dontInlineMask;
        else if (dontUnroll && opcode == loopMerge)
            words[offset + 3] = (words[offset + 3] & ~unrollMask) | dontUnrollMask;
        offset += count;
    }
    return true;
}


static void generateSpirv(
    const std::string& source, const EShLanguage stage, PreparedShader& result, const ShaderLimits& limits,
    const SpirvOptimization optimization, const bool dontInline, const bool dontUnroll,
    const SpirvToolOverrides& overrides)
{
    result.errorStage = "glslang";
    if (!glslang::InitializeProcess())
    {
        result.error = "glslang initialization failed";
        return;
    }
    struct ProcessLifetime
    {
        ~ProcessLifetime() { glslang::FinalizeProcess(); }
    } process;
    glslang::TShader shader(stage);
    const auto* text = source.c_str();
    shader.setStrings(&text, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientOpenGL, 430);
    shader.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
    shader.setAutoMapBindings(true);
    shader.setAutoMapLocations(true);
    shader.setUniformLocationBase(UniformLocations::Count);
    auto resources = *GetDefaultResources();
    resources.maxFragmentUniformComponents = limits.fragmentUniformComponents;
    resources.maxFragmentUniformVectors = limits.fragmentUniformComponents / 4;
    resources.maxTextureImageUnits = limits.textureImageUnits;
    resources.maxCombinedTextureImageUnits = limits.combinedTextureImageUnits;
    resources.maxDrawBuffers = limits.drawBuffers;
    resources.maxVertexUniformComponents = limits.vertexUniformComponents;
    resources.maxVertexTextureImageUnits = limits.vertexTextureImageUnits;
    resources.maxVertexAttribs = limits.vertexAttribs;
    resources.maxVaryingFloats = limits.varyingFloats;
    resources.maxFragmentInputComponents = limits.fragmentInputComponents;
    resources.maxVertexOutputComponents = limits.vertexOutputComponents;
    resources.minProgramTexelOffset = limits.minProgramTexelOffset;
    resources.maxProgramTexelOffset = limits.maxProgramTexelOffset;
    resources.maxFragmentImageUniforms = limits.fragmentImageUniforms;
    resources.maxFragmentAtomicCounters = limits.fragmentAtomicCounters;
    resources.maxSamples = limits.samples;
    resources.maxVertexUniformVectors = limits.vertexUniformComponents / 4;
    resources.maxVaryingComponents = limits.varyingFloats;
    resources.maxVaryingVectors = limits.varyingFloats / 4;
    resources.maxFragmentInputVectors = limits.fragmentInputComponents / 4;
    resources.maxVertexOutputVectors = limits.vertexOutputComponents / 4;
    constexpr auto messages = EShMsgSpvRules;
    if (!shader.parse(&resources, 430, false, messages))
    {
        result.error = shader.getInfoLog();
        if (result.error.empty()) result.error = "glslang failed without a diagnostic";
        return;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages) || !program.mapIO())
    {
        result.error = program.getInfoLog();
        if (result.error.empty()) result.error = "glslang link or interface mapping failed";
        return;
    }
    if (!program.buildReflection())
    {
        result.error = "glslang reflection failed";
        return;
    }
    for (auto i = 0; i < program.getNumUniformVariables(); ++i)
    {
        const auto& uniform = program.getUniform(i);
        result.uniforms.emplace_back(uniform.name, static_cast<int>(uniform.layoutLocation()),
            uniform.glDefineType, uniform.size, uniform.index);
    }
    const auto* intermediate = program.getIntermediate(stage);
    if (intermediate == nullptr)
    {
        result.error = "glslang did not provide an intermediate shader";
        return;
    }
    glslang::SpvOptions options;
    options.disableOptimizer = true;
    glslang::GlslangToSpv(*intermediate, result.rawSpirv, &options);
    if (result.rawSpirv.empty())
    {
        result.error = "glslang generated an empty SPIR-V module";
        return;
    }

    spvtools::SpirvTools tools(SPV_ENV_OPENGL_4_5);
    std::string toolDiagnostic;
    const auto consumer = [&](spv_message_level_t, const char*, const spv_position_t& position, const char* message)
    {
        toolDiagnostic += "word " + std::to_string(position.index) + ": " + message + "\n";
    };
    tools.SetMessageConsumer(consumer);
    result.errorStage = "raw SPIR-V validation";
    const auto rawValid = overrides.validate ? overrides.validate(result.rawSpirv, toolDiagnostic) :
        tools.Validate(result.rawSpirv);
    if (!rawValid)
    {
        const auto validationError = std::move(toolDiagnostic);
        tools.Disassemble(result.rawSpirv, &result.rawDisassembly);
        result.error = validationError.empty() ? "SPIR-V validation failed" : validationError;
        return;
    }
    result.errorStage = "raw SPIR-V disassembly";
    toolDiagnostic.clear();
    if (!tools.Disassemble(result.rawSpirv, &result.rawDisassembly))
    {
        result.error = toolDiagnostic.empty() ? "SPIR-V disassembly failed" : toolDiagnostic;
        return;
    }

    spvtools::Optimizer optimizer(SPV_ENV_OPENGL_4_5);
    optimizer.SetMessageConsumer(consumer);
    switch (optimization)
    {
    case SpirvOptimization::Conservative:
        // Avoid code and constant-array duplication from exhaustive inlining,
        // loop unrolling, scalar replacement and private-to-local promotion.
        optimizer.RegisterPass(spvtools::CreateDeadBranchElimPass())
            .RegisterPass(spvtools::CreateEliminateDeadFunctionsPass())
            .RegisterPass(spvtools::CreateLocalSingleBlockLoadStoreElimPass())
            .RegisterPass(spvtools::CreateLocalSingleStoreElimPass())
            .RegisterPass(spvtools::CreateLocalMultiStoreElimPass())
            .RegisterPass(spvtools::CreateSSARewritePass())
            .RegisterPass(spvtools::CreateCCPPass())
            .RegisterPass(spvtools::CreateSimplificationPass())
            .RegisterPass(spvtools::CreateDeadBranchElimPass())
            .RegisterPass(spvtools::CreateRedundancyEliminationPass())
            .RegisterPass(spvtools::CreateAggressiveDCEPass(true))
            .RegisterPass(spvtools::CreateBlockMergePass())
            .RegisterPass(spvtools::CreateCFGCleanupPass())
            .RegisterPass(spvtools::CreateEliminateDeadFunctionsPass());
        break;
    case SpirvOptimization::Performance:
        optimizer.RegisterPerformancePasses(true);
        break;
    case SpirvOptimization::Size:
        optimizer.RegisterSizePasses(true);
        break;
    }
    spvtools::OptimizerOptions optimizerOptions;
    optimizerOptions.set_preserve_bindings(true);
    result.errorStage = "SPIR-V optimization";
    toolDiagnostic.clear();
    // Keep the original glslang module intact for diagnostic dumps. Mark the
    // optimizer input, not just its output, so optimization passes see the hints.
    std::vector<std::uint32_t> markedSpirv;
    if (dontInline || dontUnroll)
    {
        markedSpirv = result.rawSpirv;
        if (!markSpirvControls(markedSpirv, dontInline, dontUnroll))
        {
            result.error = "Cannot apply control flags to malformed SPIR-V module";
            return;
        }
    }
    const auto& optimizerInput = (dontInline || dontUnroll) ? markedSpirv : result.rawSpirv;
    const auto optimized = overrides.optimize ? overrides.optimize(optimizerInput, result.spirv, toolDiagnostic) :
        optimizer.Run(optimizerInput.data(), optimizerInput.size(), &result.spirv, optimizerOptions);
    if (!optimized)
    {
        result.error = toolDiagnostic.empty() ? "SPIR-V optimization failed" : toolDiagnostic;
        if (!result.spirv.empty())
        {
            const auto optimizationError = std::move(result.error);
            tools.Disassemble(result.spirv, &result.optimizedDisassembly);
            result.error = optimizationError;
        }
        return;
    }
    result.errorStage = "optimized SPIR-V validation";
    // Reapply hints to surviving functions and loops before validation
    // and disassembly of the exact binary that will be sent to OpenGL.
    if ((dontInline || dontUnroll) && !markSpirvControls(result.spirv, dontInline, dontUnroll))
    {
        result.error = "Cannot apply control flags to malformed optimized SPIR-V module";
        return;
    }
    toolDiagnostic.clear();
    const auto optimizedValid = overrides.validate ? overrides.validate(result.spirv, toolDiagnostic) :
        tools.Validate(result.spirv);
    if (!optimizedValid)
    {
        const auto validationError = std::move(toolDiagnostic);
        tools.Disassemble(result.spirv, &result.optimizedDisassembly);
        result.error = validationError.empty() ? "SPIR-V validation failed" : validationError;
        return;
    }
    result.errorStage = "optimized SPIR-V disassembly";
    toolDiagnostic.clear();
    if (!tools.Disassemble(result.spirv, &result.optimizedDisassembly))
    {
        result.error = toolDiagnostic.empty() ? "SPIR-V disassembly failed" : toolDiagnostic;
        return;
    }
    result.errorStage.clear();
}

PreparedShader prepareVertexSpirv(const ShaderLimits& limits, const SpirvOptimization optimization,
    const bool dontInline, const bool dontUnroll)
{
    PreparedShader result;
    result.source = fullscreenVertexShader;
    generateSpirv(result.source, EShLangVertex, result, limits, optimization, dontInline, dontUnroll, {});
    return result;
}

PreparedShader prepareShaderWithTools(const ShaderPreparationInput& input, const SpirvToolOverrides& overrides)
{
    const auto& common = input.common;
    const auto& source = input.source;
    const auto passSource = input.passSource;
    std::string frag = "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                       "precision highp sampler2D;\nprecision highp sampler3D;\n"
                       "precision highp samplerCube;\nuniform "
                       "vec3 iResolution; uniform float iTime, iTimeDelta, iFrameRate, "
                       "iSampleRate; uniform int iFrame; uniform vec4 iMouse, iDate; uniform "
                       "float iChannelTime[4]; uniform vec3 iChannelResolution[4];\n";
    for (int i = 0; i < 4; ++i)
        frag += std::string("uniform ") + input.samplers[i] +
                " iChannel" + std::to_string(i) + ";\n";
    std::string faceUniform;
    if (passSource == ShaderSource::CubeA)
    {
        faceUniform = "fragmentoyCubeFace";
        while (common.find(faceUniform) != std::string::npos || source.find(faceUniform) != std::string::npos)
            faceUniform += "_";
        frag += "uniform int " + faceUniform + ";\n";
    }
    if (passSource == ShaderSource::VolumeA)
    {
        faceUniform = "fragmentoyVolumeLayer";
        while (common.find(faceUniform) != std::string::npos || source.find(faceUniform) != std::string::npos)
            faceUniform += "_";
        frag += "uniform int " + faceUniform + ";\n";
    }
    if (passSource == ShaderSource::Sound)
    {
        faceUniform = "fragmentoyFirstSample";
        while (common.find(faceUniform) != std::string::npos || source.find(faceUniform) != std::string::npos)
            faceUniform += "_";
        frag += "uniform int " + faceUniform + ";\n";
    }
    frag += "#line 1 1\n" + common + "\n#line 1 2\n" + source + "\n#line 1 3\n";
    if (passSource == ShaderSource::CubeA)
        frag += "out vec4 outputColor; void main(){ vec2 uv=2.0*gl_FragCoord.xy/1024.0-1.0; "
                "vec3 d; if (" + faceUniform + "==0) d=vec3(1,-uv.y,-uv.x); "
                "else if (" + faceUniform + "==1) d=vec3(-1,-uv.y,uv.x); "
                "else if (" + faceUniform + "==2) d=vec3(uv.x,1,uv.y); "
                "else if (" + faceUniform + "==3) d=vec3(uv.x,-1,-uv.y); "
                "else if (" + faceUniform + "==4) d=vec3(uv.x,-uv.y,1); "
                "else d=vec3(-uv.x,-uv.y,-1); "
                "mainCubemap(outputColor,gl_FragCoord.xy,vec3(0),normalize(d)); }\n";
    else if (passSource == ShaderSource::VolumeA)
        frag += "out vec4 outputColor; void main(){ mainVolume(outputColor, "
            "vec3(gl_FragCoord.xy,float(" + faceUniform + ")+0.5)); }\n";
    else if (passSource == ShaderSource::Sound)
        frag += "out vec2 outputColor; void main(){ int samp=" + faceUniform +
            "+int(gl_FragCoord.x)+int(gl_FragCoord.y)*" + std::to_string(Audio::textureWidth) +
            "; outputColor=mainSound(samp,float(samp)/iSampleRate); }\n";
    else
        frag += "out vec4 outputColor; void main(){ mainImage(outputColor, gl_FragCoord.xy); }\n";
    PreparedShader result;
    result.internalName = faceUniform;
    if (!translateFragmentShader(frag, result.angleSource, result.uniformNames, result.error, input.limits))
    {
        result.errorStage = "ANGLE";
        appendShaderDiagnostics(result.error, passSource, common, source, result.diagnostics);
        return result;
    }
    result.source = assignUniformLocations(result.angleSource, result.uniformNames, faceUniform);
    if (input.spirv)
    {
        generateSpirv(result.source, EShLangFragment, result, input.limits, input.spirvOptimization,
            input.spirvDontInline, input.spirvDontUnroll, overrides);
    }
    return result;
}

PreparedShader prepareShader(const ShaderPreparationInput& input)
{
    return prepareShaderWithTools(input, {});
}
}
