# Architecture

## Goal and scope

A small native Shadertoy-compatible playground for Windows and Linux. It is not a general-purpose shader editor or rendering engine.

- C++20, CMake, desktop OpenGL 4.3 Core, GLFW, GLEW, Dear ImGui, Google test, stb_image.h, stb_image_write.h, nativefiledialog-extended, nlohmann json.
- ImGuiColorTextEdit (goossens) for GLSL editing.
- Keep `stb_image.h` and `stb_image_write.h` as ordinary repository files in `third_party/stb`, not as a submodule. Compile their implementations once in `third_party/stb/stb.cpp`.
- User shaders: GLSL ES 3.00 (`mainImage`); internal shaders may use GLSL 4.50 Core. Use native ES shader compilation in the desktop context, not source translation. All stages of a user shader program use GLSL ES 3.00.
- Target: Image, Buffer A–D, Common, four input channels per rendering pass, standard Shadertoy uniforms and static 2D/3D/cubemap assets, keyboard and mouse support. Implement incrementally.
- Out of initial scope: , audio/video playback, webcam.
- Completely out of scope, not Implemented in original web shadertoy: arbitrary shader stages, custom render graphs, online services and general-purpose material systems

## Boundaries

```text
main / composition root
  ├── platform        source code: GLFW window, GL context, input, frame loop
  ├── ui              source code: ImGui, editor, preview, channel controls
  ├── application     source code: project/session operations, playback, compile requests
  ├── persistence     source code: project files, asset catalog and CPU-side decoding
  ├── rendering       source code: shader compilation, textures, passes, GPU resources
  ├── doc             documentation
  └── resources       shadertoy textures, cubemaps, other media

ui ────────────────> application ──> core
persistence ───────────────────────> core
rendering ─────────────────────────> core
```

`core` defines the CPU-side project model and rendering contract: passes, shader sources, channel bindings, sampler settings and frame inputs. It has no OpenGL, GLFW, ImGui or filesystem dependencies.

The application coordinates use cases. Inject renderer and storage dependencies at the composition root; introduce narrow interfaces only where they establish a meaningful boundary or enable testing. UI never owns GPU resources or performs project serialization. Rendering never depends on UI, editor or persistence. The platform owns the context and outlives all GPU resources.

Suggested layout: `src/{core,application,platform,rendering,persistence,ui}`, `tests/`, `assets/`, `third_party/` (if vendoring). Use a few cohesive classes/functions, not a framework or a class for every operation.

## Project and assets

The project model is the single source of truth for authored state. Each enabled pass contains source text and four typed channel bindings. Common contains shared GLSL source, not a renderable pass. Runtime GL handles, playback counters and UI state are separate from the project model.

Use a versioned JSON project format with relative paths and stable asset identifiers. Keep the asset catalog separate from projects; preserve original Shadertoy asset identifiers and source files where available. Decode assets on the CPU and upload through the renderer. Record provenance and licensing; do not assume redistribution rights.

## Rendering contract

- One GL context and one main thread initially. Render a fullscreen triangle per pass to an offscreen texture; display the Image result through ImGui. The preview's pixel dimensions, not the window's logical dimensions, define Image resolution.
- Execute enabled buffers A, B, C, D in order, then Image. Each buffer has two textures. Read current-frame results of earlier passes and previous-frame results of the same or later passes. Never sample the active render target. Initialize feedback textures deterministically and reset on explicit restart or resize.
- Use a generated GLSL ES header, Common source, user source and a `main()` wrapper calling `mainImage`. Centralize the compatibility contract and diagnostic line mapping. Declare channel sampler types from bindings; changing a sampler type requires recompilation.
- Supply `iResolution`, `iTime`, `iTimeDelta`, `iFrame`, `iFrameRate`, `iMouse`, `iDate`, `iSampleRate`, `iChannelTime[4]` and `iChannelResolution[4]`. Preserve Shadertoy coordinate, time and mouse conventions; define deterministic values for unsupported inputs. Verify conventions against reference shaders rather than guessing.
- Support channel filtering, wrapping and vertical flip where applicable. Use explicit texture formats, sampling and color-space rules; do not silently apply gamma conversions. Prefer floating-point buffer targets for shader feedback.
- Compile/link candidate programs separately. Replace a working program only on success; report errors by pass and source line. Failed edits must not destroy the previous working preview. Apply incompatible binding/program changes together.
- Manage GL resources with move-only RAII ownership. Keep pass ordering and texture selection explicit and centralized. Set required GL state at pass boundaries; do not depend on ImGui's state. Treat zero-sized previews safely.

## Verification strategy

CPU tests (CTest): project validation and serialization round trip, shader source assembly, pass/channel scheduling, frame inputs and coordinate conversion. Keep these independent of a GL context.

GPU smoke tests: create a GLFW context, compile an ES 3.00 shader, render a known result, read back pixels, test feedback across frames and failed recompilation. GPU tests require a working context; report unavailable environments explicitly. Use software GL where practical. Test Windows and Linux; do not claim cross-platform support from a single-platform run.

Prefer a working vertical slice (Image + editor + compile + preview), then extend it with buffers, assets and persistence. Avoid speculative infrastructure.
