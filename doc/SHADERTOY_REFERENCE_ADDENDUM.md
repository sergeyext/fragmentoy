# Shadertoy reference — additional implementation notes

Research snapshot: 2026-12-02. Companion to [SHADERTOY_COMPATIBILITY.md](SHADERTOY_COMPATIBILITY.md); only additional details are recorded here. Existing architecture and approved scope take precedence. Community observations and independent importers are evidence, not a normative specification. Recommendations below are proposed Fragmentoy behavior unless explicitly verified.

## 1. Import format

The official [API](https://www.shadertoy.com/api) could not be retrieved. The following wire-format details are corroborated by [SHADERed's importer](https://github.com/dfranx/PluginShadertoy/blob/master/Shadertoy.cpp), [goshadertoy](https://pkg.go.dev/github.com/richinsley/goshadertoy/api) and [Tellusim's importer](https://github.com/Tellusim/Shadertoy/blob/main/main.py).

- API retrieval: `GET /api/v1/shaders/{shaderId}?key={appKey}`. Response contains `Shader` or an `Error`. A public shader is not necessarily API-accessible ([example integration](https://github.com/matthewwachter/td-shadertoy)). Network access is not needed for local JSON import.
- `Shader.info` carries metadata (`id`, `name`, `username`, `description`); `Shader.renderpass` is an array. Exported files can also have the shader object at the root; verify variants against actual fixtures.
- Each pass has `name`, `type`, `code`, `inputs`, `outputs`. Relevant pass types are `common`, `buffer`, `image`. Input entries specify `channel`, `id`, `ctype`, `src`, `sampler`; output entries contain `id` and `channel`. Channel numbers are explicit slots, not positions in the input array. Resolve buffer references by input/output ID, not the input filename or array order.
- Typical `ctype` values: `texture`, `cubemap`, `volume`, `buffer`, `keyboard`. Unsupported types must be reported, not silently replaced with ordinary images. The sampler filter token for nearest is `point`; other tokens are `linear`, `mipmap`. Flags such as `vflip` and `srgb` may be JSON strings (`"true"`, `"false"`); some importers use booleans. Parse explicitly. `internal` is another sampler field; do not infer semantics without evidence.

Implementation guidance: keep external JSON parsing separate from the native project model. Preserve source attribution and pass text, validate channel range 0–3 and duplicate slots, unresolved output IDs, and unknown pass types. Accept only documented/tested variants. An importer must not silently execute a partial project as if it were complete. Do not add a network client solely to support this format.

## 2. Uniform and input details

Sources: [Special Shadertoy features](https://shadertoyunofficial.wordpress.com/2016/07/20/special-shadertoy-features/), [Natron Shadertoy documentation](https://natron.readthedocs.io/en/v2.4.2/plugins/net.sf.openfx.Shadertoy.html), [Natron implementation](https://github.com/NatronGitHub/openfx-misc/blob/master/Shadertoy/Shadertoy.cpp), [PixelFlow implementation](https://github.com/diwi/PixelFlow/blob/master/src/com/thomasdiewald/pixelflow/java/imageprocessing/DwShadertoy.java).

| Detail | Implication |
|---|---|
| `iResolution.z` represents pixel aspect ratio | Use `1.0` for ordinary square pixels, not window aspect ratio. |
| `iChannelResolution[n].z` | Determine actual convention for 2D, cube and volume separately. Proposed: 1 for 2D, actual depth for volume; cube value needs verification. |
| `iSampleRate` is a float, commonly 44100 | Keep the standard declaration even without audio support. Use an explicit project default (44100 proposed). |
| `iDate.w` is fractional seconds since local midnight | Separate civil clock from playback clock. Do not use Unix timestamps. |
| `iDate.x/y/z` calendar fields | Sources disagree: Neyret describes a year offset and zero-based month; Natron uses ordinary year, month 0–11, day 1–31. Verify against the live reference before freezing fixtures; ordinary year and zero-based month are a provisional choice. |
| Historical `iGlobalTime` name | Legacy shaders may use it; do not inject the alias unless legacy support is approved. |
| Mouse positions are reported as integer pixel coordinates | Do not add the half-pixel offset used for fragment centers. Verify rounding at fractional DPI and at viewport edges. |
| `iCh0`–`iCh3` | Reported undocumented per-channel `.loaded` and `.time` members. Do not expose without verifying the full interface. [Probe](https://www.shadertoy.com/view/tcfcRN). |

Implementation guidance: use standard array declarations (`float iChannelTime[4]`, `vec3 iChannelResolution[4]`), not packed vector substitutions. Optimized-out uniforms are normal; missing GL uniform locations must not be treated as compile failures. Test non-square render targets and channels of different dimensions. Verify static-channel and buffer time values independently; do not assume they follow `iTime`.

## 3. Initialization and playback edge cases

Source: [Classical corner cases](https://shadertoyunofficial.wordpress.com/2019/01/26/classical-corner-cases/).

- A shader can observe an absent/unready input as a 1×1 level-zero texture. Its reported channel metadata may nevertheless be zero. Do not equate the physical fallback size with logical source dimensions. The article does not establish fallback alpha.
- Level zero being ready does not imply higher mip levels are ready. A binding must not be marked usable with an incomplete mip chain when mip filtering is selected.
- Some shaders compare channel dimensions across frames to detect rebinding. Update metadata atomically with the replacement texture; avoid exposing the new dimensions with old pixels.
- Resize reports indicate that shrinking can truncate stored data. This supports investigating a crop/copy policy rather than scaling numeric history; exact anchoring and grow behavior are unverified.
- Website live thumbnails reportedly start with `iFrame == 0` and `iTime == 10`. Keep these clocks independent. This is not a requirement to implement thumbnails or to start normal playback at 10 seconds.

## 4. Asset-specific details

Sources: [Special Shadertoy features](https://shadertoyunofficial.wordpress.com/2016/07/20/special-shadertoy-features/), [media catalogue](https://shadertoyunofficial.wordpress.com/2019/07/23/shadertoy-media-files/), [Tellusim loader](https://github.com/Tellusim/Shadertoy/blob/main/main.py).

- Noise: the documented RGBA noise relationship uses an offset of (37, 17) between R/G and B/A when not vertically flipped. Verify the direction and applicable asset against raw bytes; a generic RNG texture is not equivalent.
- Font atlas: 1024×1024, 16×16 tiles of 64×64 texels. Red is glyph coverage, alpha is signed-distance data, green/blue contain gradient data. Preserve every component and the tile ordering. [Reference](https://www.shadertoy.com/view/MtVXRd); [CC0 generator](https://github.com/otaviogood/shader_fontgen) is an independent option, not proof that the original asset is CC0 or identical.
- Bayer data includes a 64-element rank permutation; preserve exact levels. Treat noise, Bayer and font data as linear numeric inputs rather than display-color images.
- Cube file naming in an independent loader: `name.ext` is the initial face, followed by `name_1.ext` through `name_5.ext`. This is a filename convention, not verified face-axis mapping. Resolve all six files before accepting the resource.
- Volume catalogue identifies [Gray Noise 3D](https://www.shadertoy.com/media/a/27012b4eadd0c3ce12498b867058e4f717ce79e10a99568cca461682d84a4b04.bin) and [RGBA Noise 3D](https://www.shadertoy.com/media/a/aea6b99da1d53055107966b59ac5444fc8bc7b3ce2d0bbb6a4a3cbae1d97f3aa.bin). The original gray example reports dimensions 32³. Use these IDs to check the local catalogue; do not infer the second volume's dimensions or data type from the first. Direct downloads could not be verified.

The two bundled volume files were inspected locally: both have a 20-byte header with `BIN\0`, three little-endian 32-bit dimensions (32 × 32 × 32), an 8-bit channel count (1 for Grey Noise3D, 4 for RGBA Noise3D), and zero layout and 16-bit format fields. Their payloads are respectively 32768 and 131072 bytes of unsigned 8-bit components. Other layout and format values remain unverified.

Implementation guidance: test odd-width single-channel images (pixel unpack alignment), alpha-bearing data, and asymmetric cube faces. Use explicit texture formats/swizzles. Do not force every decoded asset into display-oriented RGBA if that changes observed channel values.

## 5. Additional acceptance probes

Use synthetic inputs; the following supplements, rather than repeats, the existing fixture list.

- Import JSON with out-of-order, sparse channels, feedback IDs, boolean/string sampler flags, and an unsupported source. Check diagnostics and preservation of metadata.
- Freeze civil time at January 1 and a fractional time after midnight; test year/month offsets after reference confirmation. Include midnight rollover independently of playback reset.
- Compile an ordinary shader that reads only one uniform and one channel; inactive uniforms must not cause errors. Test `iSampleRate` without audio.
- Rebind a channel to a different-sized texture and check that metadata and texels change together.
- Inspect local noise correlation and font channels without storing third-party pixels in test fixtures. Test cube filenames separately from direction mapping.

## Verification limits

[Official How To](https://www.shadertoy.com/howto), API documentation, live shaders and direct media downloads were inaccessible in this research session. All three requested community articles were readable, including the media catalogue's comments; some image-only catalogue entries were unavailable as text. The API field notes were checked against independent implementations, not a live API response. No runtime probes were executed. Do not promote unresolved details to requirements or enable additional features without approval.
