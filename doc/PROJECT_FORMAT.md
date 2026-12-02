# Fragmentoy project format

A Fragmentoy project is a UTF-8 JSON file with the suggested extension
`.fragmentoy.json`. Use the File menu to create, open, or save it.
The root object contains `format`
equal to `"fragmentoy"`, the integer `version` equal to `1`, and `passes`.
`passes.image` is required. `passes.common` and `passes.bufferA` through
`passes.bufferD` are optional. Their presence enables the corresponding
source. Common contains a `source` string. Each rendering pass contains a
`source` string and exactly four entries in `channels`.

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
`repeat`, and `true`. Volume and keyboard channels are reserved for future
runtime support. They are retained when a project is opened and saved, and
produce a warning in stderr. Non-default flip settings for source types
without flip support also produce a warning.

## Example project

```json
{
  "format": "fragmentoy",
  "version": 1,
  "passes": {
    "image": {
      "source": "void mainImage(out vec4 color, in vec2 p) { color = texture(iChannel0, p / iResolution.xy); }",
      "channels": [
        {"type": "buffer", "buffer": "A", "sampler": {"filter": "linear", "wrap": "clamp", "flipY": true}},
        {"type": "texture2d", "asset": {"path": "textures/image.png"}},
        null,
        null
      ]
    },
    "common": {"source": "// Shared GLSL"},
    "bufferA": {
      "source": "void mainImage(out vec4 color, in vec2 p) { color = vec4(1.0); }",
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
