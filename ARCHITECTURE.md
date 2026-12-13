# Fragmentoy architecture

## Scope and baseline

Fragmentoy is a native Shadertoy playground for Windows and Linux. The target is Image, optional Buffer A–D, Cube A, Volume A and procedural Sound, Common, four input channels per rendering pass, static 2D/3D/cubemap assets, local video inputs, keyboard and mouse. Audio file playback, audio input and webcam are outside the scope. Arbitrary shader stages, custom render graphs, online services and material systems are outside the product scope.

Use the existing C++20 stack in `CMakeLists.txt`, including the goossens ImGuiColorTextEdit editor. Keep the two stb headers vendored as ordinary files with their implementations compiled once in `third_party/stb/stb.cpp`.

Require desktop OpenGL 4.3 Core. Compile the shared fullscreen-triangle vertex shader using desktop GLSL 4.30 Core and gl_VertexID. Translate each Shadertoy fragment shader with ANGLE before compiling it with the driver.

## Boundaries and lifetime

These are responsibilities within the executable. Introduce files and targets as the milestones need them.

| Owner | Responsibility and dependency direction |
| --- | --- |
| Core | CPU values for authored passes, channel sources and sampler settings, plus frame inputs. Independent of GL, GLFW, ImGui, filesystem and JSON. |
| Application | Owns the editable project, playback and compile requests. Coordinates concrete storage and renderer operations using CPU values. Keeps diagnostics and playback state outside the saved model. |
| Persistence | Maps versioned JSON and project-relative paths to the core model. Resolves stable asset IDs through a separate catalog and decodes media into CPU pixels with dimensions and format. |
| Rendering | Consumes project values, decoded pixels and frame inputs. Owns programs, samplers, textures and framebuffers. Has no dependency on persistence or UI. |
| UI | Presents and edits the application’s authored state, including source that fails compilation. Reports preview bounds and borrows the Image texture for display. |
| MCP | Optional inbound local adapter. SDK request threads do not own or mutate application state; project, UI, playback, renderer and GL operations remain on the main thread. |
| Git | Concrete read-only repository access and in-memory line diff. The application coordinates an owned worker and cached baselines; UI receives plain marker values. Git does not depend on UI, rendering or the shader compiler. |
| Platform and main | Own GLFW, the window, context and event loop. Main wires the concrete dependencies. ImGui backend integration owns its own GL objects. |

Use one GL context on the main thread. Make the context current before initializing GLEW, the renderer and the ImGui GL backend. Lay out the preview before sizing its target. Keep the displayed texture valid until ImGui submits its draw data. On shutdown or partial initialization failure, release backend and renderer resources with the context current, then destroy the window and terminate GLFW. Use move-only RAII for owned GL objects.

### Source layout

| Path | Responsibility |
| --- | --- |
| `main.cpp` | Calls the application entry point and reports startup and runtime exceptions. |
| `src/App/` | Coordinates the frame loop. `ProjectSession` owns authored and saved state, while `Playback` owns the frame clock and mouse state. |
| `src/Ui/` | Owns the ImGui workspace, editor instances, widgets and input collection. Draws borrowed texture handles and sends commands to the application. |
| `src/Platform/` | Owns GLFW, the OpenGL context, ImGui backends, native dialogs and the OpenGL cache used for browser thumbnails. |
| `src/Render/` | Owns shader programs, pass targets and rendering. `ImageInputs.hpp` defines the CPU-only contract for decoded inputs and frames. |
| `src/Assets/` | Resolves channel sources and decodes static media into rendering input values. |
| `src/Video/` | Owns video decoding, frame queues and playback coordination. |
| `src/Project/` | Defines the authored model, paths and [native JSON storage](doc/PROJECT_FORMAT.md). The `fragmentoy_project` CMake target keeps its JSON dependency private. |
| `src/Git/` | Reads shader baselines from Git HEAD and calculates line changes without exposing libgit2 types. |

Local video assets use stable catalog IDs or project-relative paths, with packaged first-frame previews. Authored bindings and sampler settings are saved; decoder, queue and playback state are transient.

Each active video source has one CPU decoding worker shared by all bindings. The worker owns its FFmpeg decoder and publishes converted top-down RGBA8 frames into a fixed-capacity preallocated queue; the queue capacity is defined once in `Video/VideoConfig.hpp`. The main thread selects a loop-aware presentation timestamp against the project playback clock and uploads the reserved frame through the CPU rendering input boundary. Workers never call OpenGL. Renderer-owned immutable array storage and texture views keep sampling compatible with `sampler2D`. The selected frame and its loop-local timestamp remain the same across all passes of a simulation frame. These timing choices are Fragmentoy conventions.

The dedicated worker probes dimensions and preallocates all queue slots during initialization, before decoding or publishing frames. This keeps media setup off the context-owning thread. Shutdown requests cancellation and joins the worker before its storage is destroyed.

Pause freezes the project clock and video frame. Restart publishes a retained first frame immediately and resets decoding generations, including while paused. Project replacement clears playback and workers; recompilation, sampler changes and viewport resize preserve them. Failed compilation retains the working bindings and their workers. Interactive rendering never waits for a decoded frame; deterministic automated execution can wait for its requested timestamp or an error.

The application borrows the platform context and destroys the renderer and thumbnail cache before the context. The media decoder uses the CPU input contract. The workspace receives the authored project and borrows textures for the duration of the frame.

The executable and in-process automated runs link the same application code. Automated runs provide a hidden context,
explicit preview pixel dimensions, deterministic clock and input snapshots, and a frame limit at the platform boundary.
They use the same project session, compilation and frame execution as the desktop preview, then capture the Image pass.

C++ namespaces use the root `Ftoy` followed by the PascalCase paths under `src/`, including capitalization. For example,
`src/Render/ImageRenderer.cpp` implements `Ftoy::Render::ImageRenderer`.

## Shader and frame contract

- Each enabled rendering pass has source and exactly four channel slots. Prepend Common to the fragment source of every enabled pass. Generate the ES header (including precision), uniforms, Common, pass source and fragment entry point in one place. Translate the assembled source using ANGLE with uninitialized locals initialized to zero; preserve the authored source unchanged. The wrapper passes the output color and `gl_FragCoord.xy` to `mainImage`. Cube A instead calls `mainCubemap(out vec4, in vec2, in vec3, in vec3)` with face-local pixel coordinates, zero ray origin and normalized OpenGL cubemap face direction. Map ANGLE diagnostics back to Common or the named pass and original line. Report subsequent driver errors without claiming a mapping from translated source to authored source.
- Derive sampler declarations and runtime bindings from the same channel description. Use `sampler2D` for static images, video, buffers and keyboard, `sampler3D` for volumes and `samplerCube` for cubemaps. Honor per-channel filtering and wrapping even when two channels share a texture. Apply vertical flip where supported. Preserve original media and identifiers in `resources/`. Record provenance and licensing alongside catalog entries.
- For each unbound channel use the renderer’s shared 1×1 RGBA8 texture with normalized RGBA (0, 0, 0, 1), a `sampler2D`, nearest filtering and clamp-to-edge. Report zero for its channel resolution and time. This fallback is a Fragmentoy convention.
- Allow ordinary user-declared uniforms and leave them at their GLSL ES link-time zero values. Reflect each linked candidate before publication. Reject unsupported active custom samplers and active uniform blocks with a pass diagnostic. Custom uniform controls are outside scope.
- Supply `vec3 iResolution` (target pixels, pixel aspect 1), `float iTime`, `float iTimeDelta`, `int iFrame` (first frame 0), `float iFrameRate`, `vec4 iMouse`, `vec4 iDate`, `float iSampleRate`, `float iChannelTime[4]` and `vec3 iChannelResolution[4]`. For bound channels, report the input dimensions.
- Draw one fullscreen triangle per pass. Size Image and the initial buffers in preview framebuffer pixels. Skip zero-sized previews without advancing the shader frame or swapping feedback. Establish viewport, framebuffer, program, bindings and relevant raster state at each pass. Keep intermediate values linear and use explicit target formats and presentation color conversion.
- Run enabled buffers A through D, then Cube A, Volume A, Sound, and Image. Each buffer owns two equal-sized floating-point targets. Sample its latest completed texture, draw to the other and swap immediately after that pass. This gives earlier producers’ current frame and self/later producers’ previous frame, including cycles. Clear both buffer textures to RGBA (0, 0, 0, 0) on creation, restart and target resize. Image is a separate offscreen output. The [feedback fixture](doc/shadertoy_buffers.txt) gives exact readback values.
- Cube A is an optional generated cubemap, distinct from static assets. It owns two complete cubemaps, each with six fixed 1024×1024 linear RGBA16F faces. Render all faces against the same previous cube and swap only after all faces complete. Clear both cubes on creation, restart and project replacement; viewport-only resize preserves cube history. Cube A and generated cube channel resolution are (1024, 1024, 1). The same frame snapshot is used for all faces. Cube bindings use samplerCube, per-slot filtering and anisotropy, fixed clamp on all axes and no flip. These choices are Fragmentoy conventions where not independently verified.
- Volume A is an optional generated volume distinct from static assets. It owns two 128×128×128 R32F textures and publishes only after all layers complete. Its `mainVolume(out vec4, in vec3)` receives voxel-center coordinates; only red is stored, and samples return `(r, 0, 0, 1)`. Its resolution and channel resolution are `(128, 128, 128)`. Clear both histories on creation, restart and project replacement or remove/re-add; viewport resize preserves history. Per-channel filtering, wrapping on all axes and anisotropy follow static volume rules; flip is not applied. Size, storage, coordinates and ordering are Fragmentoy conventions, not verified Shadertoy behavior.
- For Cube A face coordinates, set `u,v = 2 * fragCoord / 1024 - 1`. The unnormalized directions for OpenGL faces +X, -X, +Y, -Y, +Z, -Z are respectively `(1,-v,-u)`, `(-1,-v,u)`, `(u,1,v)`, `(u,-1,-v)`, `(u,-v,1)`, `(-u,-v,-1)`. Normalize the direction before calling `mainCubemap`.
- Stage edits that affect the executable preview. Compile and link the affected programs (all consumers for a Common edit) and prepare compatible channel bindings before publishing them together at a frame boundary. On failure retain the last working programs, bindings and feedback, keep the authored edit and show diagnostics. A failed first compile has diagnostics and no working preview.

## Procedural Sound

Sound is an optional authored pass with Common and four existing channel slots, including Keyboard and Cube A.
It is not a channel source. Its native GLSL ES 300 entry point is `vec2 mainSound(int samp, float time)`;
`samp` is the absolute zero-based sample index and `time` is that index divided by the sample rate. Sound uses
the standard uniforms and the same immutable graphics-frame input snapshot; `iResolution` is the audio target
width, height and 1. Reject a block if its last sample index exceeds the signed GLSL `int` limit; do not wrap it.
All passes share `iSampleRate`. Mouse and Keyboard support were verified by the project owner;
Sound's position in the pass order is a Fragmentoy convention, not a verified Shadertoy behavior.

Make one scheduling decision per graphics frame, issuing zero or more Sound draws. Use the compile-time parameters
in `src/Audio/AudioConfig.hpp`. Four independent RG32F texture, framebuffer, pixel buffer and fence slots support
`glReadPixels` and zero-timeout fence polling on the existing main-thread GL context. Persistent mapping is deferred.
A CPU `ma_pcm_rb` single-producer/single-consumer ring feeds the miniaudio Device API. No audio generation thread,
compute shader, SSBO, additional GL context, audio input, music playback, FFT or recording is introduced.

Pause stops playback and generation while preserving queue and sample index; resume continues. Restart clears the
queue and stale in-flight results and resets sample index and audio time. Compile preserves queued and in-flight
samples and playback; failure retains the last good program. New, open and reload reset audio state; successful
publication removing Sound stops and discards it. The audio callback's requested PCM frame count advances the
absolute playback cursor, including silence on underrun. Every generated block carries its absolute sample range:
discard expired blocks and trim expired prefixes, never playing delayed samples at a later timeline position.
Resume generation at the greater of the next submitted sample index and playback cursor. Pause freezes the cursor.
This avoids cumulative underrun-induced A/V lag, but does not correct hardware clock drift or output latency.

## Frame timing and input

Take one immutable timing, mouse and keyboard snapshot per rendered frame. Every enabled pass through Image consumes that snapshot. Clear transient key presses after the last pass.

- **Timing.** On the first frame, including the first frame after playback reset, set `iFrame = 0`, `iTime = 0`, `iTimeDelta = 1/60` seconds and `iFrameRate = 60`. Use measured playback timing on subsequent frames. Initial timing is a Fragmentoy convention.
- **Mouse.** Initialize `iMouse` to `vec4(0)`. Route mouse input through the preview and exclude editor interactions. Convert preview-local positions to bottom-left render-target pixels using the display scale. Update `xy` only on left-button press or drag. Store the click origin in `abs(zw)`. Use a positive sign for `z` while held and for `w` only on the press frame. On release set both components to the negative of their magnitudes.
- **Keyboard.** Use the classic 256×3 `GL_R8` texture with nearest filtering and clamp-to-edge. Map GLFW keys to browser `keyCode` columns. Rows 0, 1 and 2 hold the down, pressed-this-frame and toggle states respectively. Initialize all states to zero. Ignore auto-repeat for press and toggle transitions. Clear held states on focus loss.

Focus, repeat and event-order behavior are Fragmentoy conventions wherever equivalence with Shadertoy is unverified. Defer the reported November 2026 256×5 keyboard extension pending direct verification.

## Browser Bridge

The Firefox extension and native application exchange authored projects using original Shadertoy JSON over
an independent loopback WebSocket endpoint. The extension connects on demand; there is no dependency on MCP,
no manual pairing and no direct extension HTTP calls to Shadertoy. The browser adapter owns undocumented
editor hooks; the native persistence boundary owns conversion. Browser requests enter the application on
the main thread. See [Browser Bridge protocol](doc/BROWSER_BRIDGE.md) for the wire contract and current limits.

## Milestones and acceptance

| Order | Deliverable | Observable acceptance |
| --- | --- | --- |
| 1 | Image, editor, compile and preview | On the minimum context a native ES program renders a known pixel. Read back the fallback texel, zero channel metadata and an ordinary custom uniform. Verify reflection rejects an active custom sampler or uniform block. An edit changes the pixel. A syntax error identifies the source line and the last valid shader keeps drawing. A scaled or collapsed preview sizes and resumes correctly. |
| 2 | Common, buffers and playback | CPU tests cover shader assembly, source mapping, frame inputs, coordinate conversion and channel selection. GPU readback matches the feedback fixture across frames, restart and resize. Compare timing in Buffer A and Image on startup, on a measured frame and after reset. A broken Common edit cannot partially update running passes. |
| 3 | Static assets and input channels | Sample known texels from a 2D image, volume slice and each cubemap face. Check orientation, per-slot sampling, mouse press/drag/release signs and editor exclusion. Compare keyboard rows in Buffer A and Image across press, repeat, release and focus loss. An incompatible sampler edit retains the working preview. |
| 4 | Project save/load and catalog resolution | CPU tests round-trip authored source, bindings, sampler settings, stable IDs and relative paths. Reopen a relocated project with its assets. Report malformed data, unknown versions and unresolved assets without losing the open project. |
| 5 | Generated Cube A | CPU tests round-trip the optional pass and generated bindings, including cycles and source paths. GPU readback checks all six directions, complete-cube feedback, pass ordering, mipmaps, restart and viewport resize, and failed compilation retaining the last valid preview. |

Use the build and test workflow in [AGENTS.md](AGENTS.md). Run deterministic GPU pixel checks with a hidden GLFW context and exercise the visible editor/preview for interaction checks. Record Windows and Linux results separately.
