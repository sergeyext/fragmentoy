# Fragmentoy architecture

## Scope and baseline

Fragmentoy is a native Shadertoy playground for Windows and Linux. The target is Image, optional Buffer A–D, Common, four input channels per rendering pass, static 2D/3D/cubemap assets, keyboard and mouse. Audio/video playback and webcam are outside the initial scope. Arbitrary shader stages, custom render graphs, online services and material systems are outside the product scope.

The repository currently has a console entry point, CMake dependencies and static media. The sections below specify implementation work. Use the existing C++20 stack in `CMakeLists.txt`, including the goossens ImGuiColorTextEdit editor. Keep the two stb headers vendored as ordinary files with their implementations compiled once in `third_party/stb/stb.cpp`.

Require desktop OpenGL 4.3 Core. Compile both stages of each Shadertoy program natively using #version 300 es. Use a shared fullscreen-triangle vertex shader based on gl_VertexID.

## Boundaries and lifetime

These are responsibilities within the executable. Introduce files and targets as the milestones need them.

| Owner | Responsibility and dependency direction |
| --- | --- |
| Core | CPU values for authored passes, channel sources and sampler settings, plus frame inputs. Independent of GL, GLFW, ImGui, filesystem and JSON. |
| Application | Owns the editable project, playback and compile requests. Coordinates concrete storage and renderer operations using CPU values. Keeps diagnostics and playback state outside the saved model. |
| Persistence | Maps versioned JSON and project-relative paths to the core model. Resolves stable asset IDs through a separate catalog and decodes media into CPU pixels with dimensions and format. |
| Rendering | Consumes project values, decoded pixels and frame inputs. Owns programs, samplers, textures and framebuffers. Has no dependency on persistence or UI. |
| UI | Presents and edits the application’s authored state, including source that fails compilation. Reports preview bounds and borrows the Image texture for display. |
| Platform and main | Own GLFW, the window, context and event loop. Main wires the concrete dependencies. ImGui backend integration owns its own GL objects. |

Use one GL context on the main thread. Make the context current before initializing GLEW, the renderer and the ImGui GL backend. Lay out the preview before sizing its target. Keep the displayed texture valid until ImGui submits its draw data. On shutdown or partial initialization failure, release backend and renderer resources with the context current, then destroy the window and terminate GLFW. Use move-only RAII for owned GL objects.

## Shader and frame contract

- Each enabled rendering pass has source and exactly four channel slots. Prepend Common to the fragment source of every enabled pass. Generate the ES header (including precision), uniforms, Common, pass source and fragment entry point in one place. The wrapper passes the output color and `gl_FragCoord.xy` to `mainImage`. Map diagnostics back to Common or the named pass and original line.
- Derive sampler declarations and runtime bindings from the same channel description. Use `sampler2D` for static images, buffers and keyboard, `sampler3D` for volumes and `samplerCube` for cubemaps. Honor per-channel filtering and wrapping even when two channels share a texture. Apply vertical flip where supported. Preserve original media and identifiers in `resources/`. Record provenance and licensing alongside catalog entries.
- Snapshot playback and input once per shader frame. Supply `vec3 iResolution` (target pixels, pixel aspect 1), `float iTime`, `float iTimeDelta`, `int iFrame` (first frame 0), `float iFrameRate`, `vec4 iMouse`, `vec4 iDate`, `float iSampleRate`, `float iChannelTime[4]` and `vec3 iChannelResolution[4]`. Channel dimensions describe the bound input. Convert pointer and click origin from preview-local logical coordinates to bottom-left target pixels, accounting for display scale. Verify mouse button signs and keyboard down/press/toggle rows with reference shaders.
- Draw one fullscreen triangle per pass. Size Image and the initial buffers in preview framebuffer pixels. Skip zero-sized previews without advancing the shader frame or swapping feedback. Establish viewport, framebuffer, program, bindings and relevant raster state at each pass. Keep intermediate values linear and use explicit target formats and presentation color conversion.
- Run enabled buffers A through D, then Image. Each buffer owns two equal-sized floating-point targets. Sample its latest completed texture, draw to the other and swap immediately after that pass. This gives earlier producers’ current frame and self/later producers’ previous frame, including cycles. Clear both sides to zero on creation, restart and target resize. Image is a separate offscreen output. The [feedback fixture](doc/shadertoy_buffers.txt) gives exact readback values.
- Stage edits that affect the executable preview. Compile and link the affected programs (all consumers for a Common edit) and prepare compatible channel bindings before publishing them together at a frame boundary. On failure retain the last working programs, bindings and feedback, keep the authored edit and show diagnostics. A failed first compile has diagnostics and no working preview.

## Milestones and acceptance

| Order | Deliverable | Observable acceptance |
| --- | --- | --- |
| 1 | Image, editor, compile and preview | On the minimum context a native ES program renders a known pixel. An edit changes it. A syntax error identifies the source line and the last valid shader keeps drawing. A scaled or collapsed preview sizes and resumes correctly. |
| 2 | Common, buffers and playback | CPU tests cover shader assembly, source mapping, frame inputs, coordinate conversion and channel selection. GPU readback matches the feedback fixture across frames, restart and resize. A broken Common edit cannot partially update running passes. |
| 3 | Static assets and input channels | Sample known texels from a 2D image, volume slice and each cubemap face. Check orientation, per-slot sampling, keyboard transitions and preview-relative mouse coordinates. An incompatible sampler edit retains the working preview. |
| 4 | Project save/load and catalog resolution | CPU tests round-trip authored source, bindings, sampler settings, stable IDs and relative paths. Reopen a relocated project with its assets. Report malformed data, unknown versions and unresolved assets without losing the open project. |

Use the build and test workflow in [AGENTS.md](AGENTS.md). Run deterministic GPU pixel checks with a hidden GLFW context and exercise the visible editor/preview for interaction checks. Record Windows and Linux results separately.

## Decisions still needed

- Before finalizing uniform and channel fixtures, settle deterministic defaults for unbound channels, and the first frame’s delta/rate. Confirm mouse and keyboard edge cases against Shadertoy.
- Before asset acceptance, confirm the supplied volume encoding and cubemap face orientation with a known reference. Before distributing bundled assets, verify provenance and permissions per asset. The existing `resources/LICENSE` records an attribution belief.
