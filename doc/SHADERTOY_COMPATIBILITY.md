# Shadertoy compatibility research

Research snapshot: 2026-12-02. Supplemental reference for Fragmentoy, not a replacement for ARCHITECTURE.md or AGENTS.md. Implement only approved scope. The original website was inaccessible during research; community observations are not a normative specification. Verify uncertain behavior with reference probes before claiming exact compatibility.

## Sources

- [Official How To](https://www.shadertoy.com/howto) and [API](https://www.shadertoy.com/api) (not directly accessible during research).
- [IQ's input reference playlist](https://www.shadertoy.com/playlist/XdXzDf), linked by Fabrice Neyret; individual shaders require manual verification.
- [Special Shadertoy features](https://shadertoyunofficial.wordpress.com/2016/07/20/special-shadertoy-features/) (updated 2026-11-20), [corner cases](https://shadertoyunofficial.wordpress.com/2019/01/26/classical-corner-cases/), [usual tricks](https://shadertoyunofficial.wordpress.com/2016/07/21/usual-tricks-in-shadertoyglsl/), [programming tricks](https://shadertoyunofficial.wordpress.com/2019/01/02/programming-tricks-in-shadertoy-glsl/), [advanced tricks](https://shadertoyunofficial.wordpress.com/2021/03/09/advanced-tricks/), [performance](https://shadertoyunofficial.wordpress.com/2023/11/26/performance-tricks/), [compatibility](https://shadertoyunofficial.wordpress.com/2016/07/22/compatibility-issues-in-shadertoy-webglsl/) and [compiler problems](https://shadertoyunofficial.wordpress.com/2017/11/19/avoiding-compiler-crash-or-endless-compilation/) — Fabrice Neyret.
- [WebGL2 Fundamentals: Shadertoy](https://webgl2fundamentals.org/webgl/lessons/webgl-shadertoy.html), [Nathan Vaughn: channels and buffers](https://inspirnathan.com/posts/62-shadertoy-tutorial-part-15/).
- [Media catalogue](https://shadertoyunofficial.wordpress.com/2019/07/23/shadertoy-media-files/), [asset mirror](https://github.com/brisingre/shadertoy-media), [Go API/volume parser documentation](https://pkg.go.dev/github.com/richinsley/goshadertoy/api).
- [Reinder Nijhoff's WebGL runtime](https://github.com/reindernijhoff/shadertoy-package) and [shader archive](https://github.com/reindernijhoff/shadertoy). Independent implementations, not authoritative.
- Founders: [SIGGRAPH Asia 2014 course](https://www.poljeremias.com/publication/siggraphasia2014/), [GTC multipass talk](https://www.poljeremias.com/publication/gtc2016_1/). Historical material, not a current specification.

## Host contract and implementation implications

- Generate a GLSL ES 3.00 program with standard inputs, typed channel samplers and `mainImage` wrapper. Pass pixel-center coordinates with lower-left origin. Never initialize the user's output to conceal missing assignments. Preserve source/tab diagnostics using `#line`. Common is shared source, not a render pass; changing it invalidates all dependent programs. Verify whether Common functions can directly reference pass-specific uniforms; community documentation reports restrictions. Do not blindly expose extra symbols or rewrite user code.
- Execute A, B, C, D, Cube A, Volume A, Sound, Image in fixed order. Sound scheduling and its position are Fragmentoy conventions; the project owner verified Sound mouse and Keyboard support. This order, Cube A's fixed 1024×1024 RGBA16F faces, complete-cube ping-pong, resize policy, and zero ray origin are Fragmentoy conventions whose equivalence to Shadertoy has not been verified. Resolve each input to its latest completed result; self/later reads use history. Publish each buffer only after rendering and required mip generation. Preserve independent channel bindings. No graph sorting. Use RGBA32F for A–D: shaders store signed, HDR and packed data, not just colors. Preserve all four components; no blending, color transforms, implicit clamping or MSAA in data passes. Clear both histories on explicit reset; never clear a buffer on every draw by default without verifying discard semantics.
- Separate shader playback from UI refresh. Snapshot time, frame index, date and input once per simulation frame. Pause should not silently advance feedback; single-step advances it once if supported. Reset makes initialization on frame zero reproducible. Reported frame rate is averaged; precise averaging and first-frame values remain unverified. Preserve the project's existing first-frame convention. Use explicit resize policy; community examples detect size changes through retained buffer data, so resetting all history on resize can break them. Verify preservation, alignment and initialization of newly exposed texels.
- Use sampler state per binding (nearest/linear/mipmap, clamp/repeat); same source can be sampled with different state. Generate current mipmaps before dependent passes read them; also initialize history mipmaps before first use if needed. Test odd-sized textures. Type changes (2D/3D/cube) require recompilation. VFlip and sRGB are separate from sampler objects; do not mutate shared resources in ways that affect other bindings.
- Preserve original channel count and byte values; gray/data textures may use red-only storage. Do not automatically gamma-correct data or apply an extra display gamma transform: many shaders already encode their output. Preserve alpha in data buffers and show Image without unintended ImGui alpha compositing. Noise and font textures are structured data, not interchangeable artwork. Local assets may be ready before frame zero; report zero channel metadata for unavailable assets, without emulating network delays.
- Parse volume headers explicitly, validate dimensions/size/layout/type. A gray example has a 20-byte header; a third-party parser identifies final fields as uint8 channel count, uint8 layout, uint16 format (0 for I8, 10 for F32), not an unconditional uint32 channel count. Verify actual supplied files. Check cube face order AND orientation with asymmetric reference data. Preserve original asset IDs, do not bundle assets without permission.
- Match mouse button sign/edge semantics and keyboard frame-event lifetime. Do not let UI consume or leak preview input incorrectly. The November 2026 report of keyboard expansion to 256x5, gamepad inputs and `st_assert` needs live verification; no automatic expansion of project scope. Distinguish static cubemap/volume inputs from generated cubemap/volume passes. The approved Volume A contract (128³ R32F, voxel centers, depth in iResolution and complete-volume feedback) is a Fragmentoy convention and is not verified against live Shadertoy.
- Shader compilation/execution can stall or fail. Preserve last valid programs, provide logs and explicit compile controls; avoid promising that a CPU timeout can interrupt a blocked driver call. No new compiler or worker architecture solely to reproduce a browser limitation.
- The existing MCP project snapshot and source editing tools include enabled Cube A; render-target capture remains limited to Image and Buffer A–D and does not capture generated cube faces.

## Minimal reference probes / GPU fixtures

Use independently authored GLSL and synthetic textures; compare a few pixels with readback instead of screenshot-only tests. Add only tests relevant to implemented features.

| Probe | Expected behavior or question to settle |
|---|---|
| Pixel coordinates | First center (0.5, 0.5); actual render-target dimensions |
| A reads A and B; B reads A | Previous self/later-pass history; same-frame earlier pass |
| Float data | Negative, >1, small increments and alpha survive |
| Mip read | Latest completed pass and correct mip levels |
| Channel state | Two bindings of one image with different filtering/wrap/flip |
| Texture formats | Red-only, RGBA alpha, color encoding, 3D axis order, cube orientation |
| Common | Uniform visibility, mixed channel types, errors mapped to correct tab |
| Playback | Reset, pause/step, resize, successful/failed recompile; compare against original where uncertain |
| Input | Press/hold/release, coordinate origin, keyboard pulse across passes |
| Unbound/missing | Fallback value, textureSize and channel metadata; distinguish chosen defaults from verified reference |

Community-linked live probes: [uniform values](https://www.shadertoy.com/view/llySRh), [mouse](https://www.shadertoy.com/view/Mss3zH), [time delta](https://www.shadertoy.com/view/lsKGWV), [texture readiness / resize](https://www.shadertoy.com/view/tsjGRm), [noise](https://www.shadertoy.com/view/XslGRr), [3D input](https://www.shadertoy.com/view/4llcR4). Their contents could not be accessed during research; use them as leads for manual comparison, not as verified test oracles.
