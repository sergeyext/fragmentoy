# Fragmentoy project format

A Fragmentoy project is a UTF-8 JSON file with the suggested extension
`.fragmentoy.json`. Use the File menu to create, open, or save it.
The root object contains `format` equal to `"fragmentoy"`, the integer
`version` equal to `3`, and `passes`. Earlier versions are not supported.
`passes.image` is required. `passes.common` and `passes.bufferA` through
`passes.bufferD` are optional. Their presence enables the corresponding
source. Each pass has a `sourceFile` field containing a UTF-8 path relative
to the project file's directory. Rendering passes also contain exactly four
entries in `channels`. Source paths must be distinct from one another and
from the project file. The default names are `image.glsl`, `common.glsl`,
and `buffer-a.glsl` through `buffer-d.glsl`. Saving writes the source files
alongside the project or at their specified relative paths. Save As places
independent sources in a directory named after the destination manifest with
`.sources` appended, using the default shader names. It refuses an existing
destination manifest or shader file. Individual file replacements are atomic;
the complete multi-file save is not atomic.

The optional `metadata` object has string fields `title`, `author`,
`description`, and `createdDate`. Omitted fields default to empty strings.
Title and author are single-line text. Description can span multiple lines.
A nonempty creation date uses the local civil date in `YYYY-MM-DD` format
and must be a valid calendar date. Fragmentoy assigns it on the first
successful save of a project that has no creation date and preserves it on
subsequent saves, including Save As.

An empty channel is `null`, or an object with `"type": "none"` to retain
sampler preferences. Other channel types are `texture2d`, `cubemap`,
`buffer`, `volume`, and `keyboard`. A buffer channel has a `buffer`
field containing `"A"`, `"B"`, `"C"`, or `"D"`; the corresponding
buffer pass must be present. A texture, cubemap, or volume channel has an
`asset` object with exactly one of `id` or `path`. Bundled catalog IDs
are file stems, scoped to the channel type. A path is a UTF-8 relative
path using forward slashes, resolved against the project file's directory.
Paths may contain `..`. A cubemap path names the first face, with its other
five faces beside it using suffixes `_1` through `_5` before the extension.
Save As updates relative paths to keep pointing to the same assets.

An object channel may contain a `sampler` object with `filter` set to
`nearest`, `linear`, or `mipmap`, `wrap` set to `repeat` or `clamp`,
and `flipY` set to a boolean. Omitted fields default to `linear`,
`repeat`, and `true`. Volume channels are reserved for future runtime support. They are retained
when a project is opened and saved, and produce a warning in stderr. Keyboard
channels use nearest filtering and clamp-to-edge at runtime while preserving
the saved sampler preferences. Non-default flip settings for source types
without flip support also produce a warning.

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
        {"type": "buffer", "buffer": "A", "sampler": {"filter": "linear", "wrap": "clamp", "flipY": true}},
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
