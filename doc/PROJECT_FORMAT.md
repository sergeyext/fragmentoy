# Fragmentoy project format

A Fragmentoy project is a UTF-8 JSON file. The root object contains `format`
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
`asset` object with exactly one of `id` or `path`. IDs refer to bundled
catalog entries. A path is a UTF-8 relative path using forward slashes,
resolved against the project file's directory. Paths may contain `..`.

An object channel may contain a `sampler` object with `filter` set to
`nearest`, `linear`, or `mipmap`, `wrap` set to `repeat` or `clamp`,
and `flipY` set to a boolean. Omitted fields default to `linear`,
`repeat`, and `true`. Volume and keyboard channels are reserved for future
runtime support. They are retained when a project is opened and saved, and
produce a warning. Non-default flip settings for source types without flip
support also produce a warning.

For example:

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

Unknown keys and values, invalid paths, and unsupported format versions are
reported as errors. Runtime state such as playback time, diagnostics, output
textures, and buffer history is not stored.
