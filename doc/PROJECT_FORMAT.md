# Fragmentoy project format

A Fragmentoy project is a UTF-8 JSON file with the suggested extension
`.fragmentoy.json`. Use the File menu to create, open, or save it.
The root object contains `format` equal to `"fragmentoy"`, the integer
`version` equal to `3`, and `passes`. Earlier versions are not supported.
`passes.image` is required. `passes.common` and `passes.bufferA` through
`passes.bufferD`, `passes.cubeA`, `passes.volumeA`, and `passes.sound` are optional. Their presence enables the corresponding
source. Each pass has a `sourceFile` field containing a UTF-8 path relative
to the project file's directory. Rendering passes also contain exactly four
entries in `channels`. Source paths must be distinct from one another and
from the project file. The default names are `image.glsl`, `common.glsl`,
`buffer-a.glsl` through `buffer-d.glsl`, `cube-a.glsl`, `volume-a.glsl`, and `sound.glsl`. Saving writes the source files
alongside the project or at their specified relative paths. Save As places
independent sources in a directory named after the destination manifest with
`.sources` appended, using the default shader names. It refuses an existing
destination manifest or shader file. Individual file replacements are atomic;
the complete multi-file save is not atomic.

The optional `metadata` object has string fields `title`, `author`,
`description`, and `createdDate`. Omitted fields default to empty strings.
When metadata is written, `author` is included even if empty. New projects
have no author; Shadertoy imports supply the author, which is read-only in the UI.
Title and author are single-line text. Description can span multiple lines.
A nonempty creation date uses the local civil date in `YYYY-MM-DD` format
and must be a valid calendar date. Fragmentoy assigns it on the first
successful save of a project that has no creation date and preserves it on
subsequent saves, including Save As.

An empty channel is `null`, or an object with `"type": "none"` to retain
sampler and orientation preferences. Other channel types are `texture2d`, `cubemap`,
`buffer`, `volume`, `video`, `keyboard`, `cubeA`, and `volumeA`. A `cubeA` channel references the
generated Cube A pass, which must be present. It has no asset or buffer field;
self-references and cross-pass cycles are allowed. A `volumeA` channel similarly references the enabled generated Volume A pass without an asset or buffer field; it is distinct from a static `volume` asset. A buffer channel has a `buffer`
field containing `"A"`, `"B"`, `"C"`, or `"D"`; the corresponding
buffer pass must be present. A texture, cubemap, volume, or video channel has an
`asset` object with exactly one of `id` or `path`. Bundled catalog IDs
are file stems, scoped to the channel type. A path is a UTF-8 relative
path using forward slashes, resolved against the project file's directory.
Paths may contain `..`. A cubemap path names the first face, with its other
five faces beside it using suffixes `_1` through `_5` before the extension.
Save As updates relative paths to keep pointing to the same assets.

An object channel may contain a `sampler` object with `filter` set to
`nearest`, `linear`, or `mipmap`, `wrap` set to `repeat` or `clamp`, and
integer `anisotropy` from 1 through 16. Defaults are `linear`, `repeat`, and 1.
Texture 2D, video, buffer, static volume and generated Volume A channels use all three settings. Cubemaps use
filter and anisotropy with fixed clamp addressing; generated Cube A bindings use
the same rules. Keyboard and empty channels use fixed nearest,
clamp and anisotropy 1 while retaining saved preferences. The GPU may apply a
lower anisotropy limit; the requested value remains in the project.

The channel-level boolean `flipY` defaults to true and controls Texture 2D
orientation and video orientation. Other source types do not apply it; non-default values for bound
non-2D sources produce a warning. Existing version 3 files with `sampler.flipY` still load;
saving moves it to the channel level. If both fields occur, they must agree.
Files using the new fields may not open in older versions of Fragmentoy.

## Example project

```json
{
  "format": "fragmentoy",
  "version": 3,
  "metadata": {
    "title": "Example",
    "author": "Artist",
    "description": "A short description.\nA second line.",
    "createdDate": "2026-12-02"
  },
  "passes": {
    "image": {
      "sourceFile": "image.glsl",
      "channels": [
        {"type": "buffer", "buffer": "A", "sampler": {"filter": "linear", "wrap": "clamp", "anisotropy": 1}, "flipY": true},
        {"type": "texture2d", "asset": {"path": "textures/image.png"}},
        null,
        null
      ]
    },
    "common": {"sourceFile": "common.glsl"},
    "bufferA": {
      "sourceFile": "buffer-a.glsl",
      "channels": [null, null, null, null]
    }
  }
}
```

Unknown keys and values, invalid paths, unsupported format versions, and
unresolved assets required by supported channels are reported as errors.
GLSL with compilation errors can still be opened and saved. Fragmentoy
recreates playback time, diagnostics, output textures, and buffer history
when opening a project.
