# Local MCP access

MCP is disabled by default. Set a bearer token in Fragmentoy's environment before
launching it, including when you intend to enable the server later from the menu:

```sh
export FRAGMENTOY_MCP_TOKEN='replace-with-a-private-random-token'
./fragmentoy
```

Choose **MCP → Enable MCP server** to start it. Alternatively, request the initial
enabled state at launch:

```sh
./fragmentoy --mcp
```

The endpoint is `http://127.0.0.1:8765/mcp`. Use `--mcp-port 9000` to choose
another port, whether or not `--mcp` is present. The token must be a nonempty
valid bearer token and is required on every HTTP request. Keep it private and out
of project files, command history and version control.

Use the same menu item to stop and restart the server. Its enabled state is not
saved between launches. During shutdown the status bar shows **MCP: Stopping**
and the server checkbox is temporarily unavailable. The status bar otherwise
shows **Disabled**, **Enabled** with the configured address, or **Failed to
start**. Enabled indicates that startup was requested; it does not confirm that
the listener is ready. On failure, the checkbox is unchecked and the editor
remains usable. Hover over the failure status for guidance and see standard error
for details; after correcting the cause, check the item to retry. The token is
read at application launch, so an absent or invalid token requires restarting
Fragmentoy with a valid one in its environment.

Stopping closes the current server sessions. After restarting the server, clients
must establish a new MCP session and refresh their tool list.

For Codex CLI, make the same token available in Codex's environment and register the HTTP endpoint:

```sh
codex mcp add fragmentoy --url http://127.0.0.1:8765/mcp --bearer-token-env-var FRAGMENTOY_MCP_TOKEN
```

Run the command in the environment where Codex is configured; the token itself is not stored in the command. Restart or start a Codex session with the environment variable set. Port overrides must match the URL. The endpoint accepts the configured IPv4 Host and rejects browser origins.

## Projects and snapshots

A native project is a version 3 JSON manifest and separate GLSL source files.
Each enabled pass has a `sourceFile` path relative to the manifest directory.
See [Project format](PROJECT_FORMAT.md) for the disk format.

`get_project()` returns `path`, `dirty`, and `project`: a snapshot of the
current in-memory authored state, including unsaved edits. It retains a version
2 compatibility marker and inline `source`, while adding `sourceFile` for each
enabled pass. This snapshot is an MCP response, not the native manifest; do not
write it to disk as a project file. Absent optional passes are omitted. For an
unnamed project, `path` is empty and the relative `sourceFile` values are
planned paths, not evidence that files exist.

When enabled, `passes.cubeA` includes its inline source, `sourceFile` and four
channels. Generated cubemap bindings use channel type `cubeA`, distinct from
static `cubemap` assets. Cube A is omitted from the snapshot when absent.
Optional `passes.volumeA` likewise includes its inline source, `sourceFile` and four channels. Generated
`volumeA` bindings are distinct from static `volume` assets. Optional `passes.sound` likewise includes its
inline source, `sourceFile` and four channels.
Sound is not a channel source or image capture target.

## Tools

- `open_project(path, discard_unsaved=false)` opens an absolute native project path. Unsaved edits are refused unless discard is true. Opening does not imply successful shader compilation.
- `reload_project(discard_unsaved=false)` rereads the current manifest and shader files. It requires a named project and refuses unsaved edits unless discard is true. A failed reload preserves the current project.
- `save_project(path?)` writes the in-memory state to the current file, or to the supplied absolute path. An unnamed project requires a path. Save As uses independent shader files in `<destination manifest name>.sources/`, even in the same directory. It refuses an existing destination manifest or conflicting destination shader files.
- `get_project()` returns the in-memory snapshot described above.
- `control_passes(action="list", pass?)` lists, adds or removes passes without saving. The result is
  `{"success":true,"passes":[...]}` in Common, Buffer A–D, Cube A, Volume A, Sound, Image order, omitting absent passes.
  `add` and `remove` require a `pass` (`common`, `bufferA`–`bufferD`, `cubeA`, `volumeA`, or `sound`); `list` forbids it.
  Image is mandatory. New passes use the bundled defaults. Removing a producer clears its channel references
  while retaining sampler preferences; no shader files are written or deleted until an explicit save.
- `control_channel(pass, channel, action="get", source?, sampler?)` reads, changes or clears one channel.
  Pass is `image`, `bufferA`–`bufferD`, `cubeA`, `volumeA`, or `sound`, and channel is an integer from 0 to 3. `get` and
  `remove` accept neither source nor sampler; `set` requires a source or at least one sampler field.
  Every success returns the current source and applicable sampler values. None and Keyboard return an empty sampler.
  Set validates the entire change before committing it; unspecified settings survive source changes and removal.

  Source objects are `{"type":"none"}`, `{"type":"keyboard"}`, `{"type":"cubeA"}`, `{"type":"volumeA"}`,
  `{"type":"buffer","buffer":"A"}`, or a `texture2d`, `cubemap`, `volume` or `video` with
  `"asset":{"id":"..."}` for a standard catalog ID or `"asset":{"path":"..."}` for a
  project-relative path. The referenced producer must exist. The sampler fields are `repeat` (boolean),
  `filter` (`nearest`, `linear`, `mipmap`) and `anisotropy` (integer 1–16). Texture 2D, video, buffers and
  static and generated volumes allow all three; static cubemap and Cube A allow filter and anisotropy, with fixed clamp;
  Keyboard and None allow none. Explicitly inapplicable fields are rejected. Values returned are authored
  preferences, even if hardware limits anisotropy. `flipY` remains separate channel orientation metadata;
  neither `flipY` nor the disk-format `wrap` token is accepted by this tool.
- `set_shader_code(pass, code)` replaces the full source of an existing `image`, `common`, `cubeA`, `volumeA`, `sound`, or `bufferA` through `bufferD` pass. It does not create a pass, compile or save.
- `compile()` compiles the current in-memory source and returns `success`, `raw_diagnostic`, and mapped `diagnostics` with source, line, column and message. It does not reread files. A shader error is a successful tool response with `success: false`; authored source remains available and a failed edit compile retains the last working preview.
- `fragmentoy_status()` is a read-only connectivity check.

Opening or reloading schedules a shader compilation; loading can succeed even when compilation fails.

For example, call `control_passes` with `{}` to list passes, with
`{"action":"add","pass":"bufferA"}` to add Buffer A, or with
`{"action":"remove","pass":"cubeA"}` to remove Cube A. Changes are authored edits;
use `compile()` to inspect compilation results and `save_project()` to persist them.

For example, `control_channel` with `{"pass":"image","channel":0,"action":"set",
"source":{"type":"buffer","buffer":"A"},"sampler":{"repeat":false,"filter":"nearest"}}`
binds Buffer A. A later `{"pass":"image","channel":0,"action":"set","sampler":{"anisotropy":8}}`
changes only anisotropy; `{"pass":"image","channel":0,"action":"remove"}` clears the binding
without discarding the saved sampler preferences.

Project operations return `success`, `path` and `dirty`; invalid arguments, absent passes, dirty refusal, I/O errors and busy or shutting-down application state are tool errors. Requests wait up to five seconds; a cancelled or expired queued request will not run. If a request has already started when its wait ends, its outcome is unknown and it may complete.

## Editing workflows

For MCP-based editing:

1. Call `open_project` with `{"path": "/absolute/path/project.json"}` and inspect `get_project()`.
2. Call `set_shader_code` with `{"pass": "image", "code": "void mainImage(out vec4 c, in vec2 p) { c = vec4(1.0); }"}` to replace the full Image source.
3. Call `compile()` and inspect `success` and diagnostics. Call `save_project()` when ready to persist the edit, or pass a new absolute `path` to save an independent copy.

For an external editor:

1. Open a named project and call `get_project()` to find the pass's `sourceFile`. Resolve it relative to the manifest directory and edit that GLSL file.
2. Call `reload_project()` to import disk changes. If Fragmentoy has unsaved edits, the call fails until those edits are saved or the caller explicitly passes `{"discard_unsaved": true}`. Discarding removes the in-memory edits.
3. Call `compile()` and inspect its result. Open and reload schedule compilation, but their successful responses report loading, not compilation success.

Calling `compile()` alone does not import external edits. Saving stale in-memory
state before reloading can overwrite external shader changes; reload first when
those disk changes should be retained.

## Smoke check

On a machine with a working desktop and OpenGL context, run:

```sh
python3 tests/mcp_smoke.py cmake-build-debug/fragmentoy
```

The script starts a disposable GUI instance with a temporary token and port, uses temporary project files, exercises authentication and the editing workflow, and terminates the instance. It is a small HTTP protocol smoke client; it does not replace the CTest suite, visual editor checks, or checks with an actual MCP SDK client. Its process termination does not test graceful window-close shutdown.

For the application framebuffer and menu, run the following on a dedicated X11
display with a working OpenGL context and the X11 and XTest libraries available:

```sh
DISPLAY=:97 python3 tests/mcp_app_image_smoke.py cmake-build-debug/fragmentoy
```

Start the display separately, for example with Xvfb. The test sends real mouse
input, so do not run it on a desktop in use. It isolates application settings
and checks the menu, modal capture, resizing, pause and restart.

## Verification record

On Linux, the commands below passed with a desktop and GL context available:

```sh
ctest --test-dir cmake-build-debug --output-on-failure
python3 tests/mcp_smoke.py cmake-build-debug/fragmentoy
```

CTest passed 5/5 tests, including GPU tests. A separate temporary cxxmcp SDK `ClientPeer` session initialized, listed tools and completed save, open, edit, compile, save and reopen, including dirty refusal, failed compilation and explicit discard. A controlled service/dispatcher harness also verified an HTTP cancellation while a request was queued and a queued request resolved during service shutdown. Those two temporary harnesses are not part of the repeatable smoke script. Codex-specific interaction, interactive visual editor behavior and Windows were not verified in that run.

For the multi-file project milestone, the full Linux build, CTest (6/6, including
GPU tests), and the expanded HTTP smoke check passed. The smoke check covers v3
files, independent Save As copies, live snapshots and external-edit reloads.
Interactive editor visuals, MCP-triggered pixel readback, graceful window-close
shutdown, Windows and a separate SDK client were not checked in that run.

## Render target images

`get_buffer_image(buffer, scale=1.0)` captures the latest completed render target.
The required, case-sensitive `buffer` is `image`, `bufferA`, `bufferB`, `bufferC`,
or `bufferD`. The optional numeric `scale` must be finite and in `(0, 1]`.
Cube A faces and atlases and direct Volume A capture are not supported by this capture tool.
Unknown arguments are rejected. The tool returns one MCP ImageContent item with
`mimeType: image/png` and base64 PNG data. For example:

```json
{"buffer": "image"}
{"buffer": "bufferA", "scale": 0.25}
```

Buffers need not be visible in the UI. Disabled targets and targets without a
completed result return an error. Capture observes the current result, including
when paused, without rendering another frame or changing feedback. After restart,
resize or project replacement, a target is available after it has rendered again.
Failed compilation retains the last valid result when available.

The PNG is top-row first with opaque alpha. Floating-point buffer RGB values are
clamped to [0, 1], with no tone mapping or extra gamma conversion; source alpha is
ignored. Each output dimension is `max(1, floor(source dimension * scale))`.
At reduced scales a single linear GPU blit supplies the image, which is not a
high-quality area filter for large reductions. Readback synchronizes with the GPU
and PNG encoding uses CPU time and memory. Capture dimensions that exceed the PNG encoder limits return an error; scale is
never changed automatically.

The server does not send tool-list change notifications when optional tools
become available or unavailable. Clients that cache tool descriptions need to
refresh their tool list or reconnect. Previously sent model context cannot be
removed by the server.

## Application framebuffer images

When enabled, `get_app_image()` takes no arguments and returns one PNG MCP
ImageContent item. It captures the entire composited application client area at
its actual framebuffer pixel dimensions, including ImGui menus, editor, preview
and visible ImGui modal dialogs. The image is top-row first and opaque. Native
file dialogs, window decorations and other applications are outside the image.

The readback occurs only for an accepted request, after ImGui drawing and before
buffer swap; it does not request an extra frame or change playback. A minimized
or unavailable framebuffer returns an error. Queued requests may expire or be
cancelled, including if the tool is disabled before capture begins.

The **MCP → Enable get_app_image** checkbox is next to File in the normal
editor menu. It is off by default and can be changed even when the MCP server
was not started. The checkbox changes tool availability immediately when the
server is running; it does not start the server or change its token or port.
The preference is application-wide and does not modify the open project or
ImGui settings.

The preference is saved on each change in `settings.json` as
`{"version":1,"mcp":{"appImageEnabled":false}}` (with `true` when enabled).
On Linux the path is `$XDG_CONFIG_HOME/fragmentoy/settings.json` when
`XDG_CONFIG_HOME` is absolute, or `~/.config/fragmentoy/settings.json`
otherwise. On Windows it is `%LOCALAPPDATA%/Fragmentoy/settings.json`.
Missing settings default to disabled. Invalid or unsupported files are left
untouched; repair or remove the file and restart Fragmentoy to enable saving.
Save errors are displayed and the checkbox and runtime availability retain
their previous values.
