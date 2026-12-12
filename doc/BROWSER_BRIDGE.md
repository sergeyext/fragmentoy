# Browser Bridge v1

Firefox only. Chromium (#75), multiple instances and further hardening are deferred. This is a local integration,
not a Shadertoy network client. The native endpoint is independent of MCP.

## Wire contract

Connect on demand to `ws://127.0.0.1:18765` from the privileged extension background context. One operation per
connection; all messages are UTF-8 JSON text objects. An open handshake is sufficient to probe availability;
the server sends no unsolicited greeting. The extension closes after the final reply. No tokens or pairing.

| Direction | Request |
| --- | --- |
| Export to Fragmentoy | `{"version":1,"id":"1","method":"export_project","project":{...}}` |
| Import from Fragmentoy | `{"version":1,"id":"2","method":"import_project"}` |

IDs are nonempty strings unique within a connection. Every reply echoes `version` and `id`.
`status` is `pending` or `awaiting_user` for intermediate replies, `success`, `cancelled` or `error`
for terminal replies. An error can include a short `message` string. Successful import_project includes a
`project` object; successful export_project has no project payload. Example:

```json
{"version":1,"id":"2","status":"success","project":{"ver":"0.1","info":{"name":"Example","description":""},"renderpass":[{"name":"Image","type":"image","code":"void mainImage(out vec4 c, in vec2 p){c=vec4(1.); }","inputs":[],"outputs":[{"id":37,"channel":0}]}]}}
```

Project is original Shadertoy interchange, not native v3 JSON: inline code and renderpass inputs/outputs
with original IDs. The native converter owns mapping supported passes/assets/samplers. Unsupported
features are ignored with contextual console warnings; compile errors do not prevent transfer.
No path on disk, credentials, or playback state is exchanged. A clean project is replaced immediately. A dirty
project with a native path is saved before replacement; a dirty project without a native path prompts for Save,
Discard or Cancel. An imported project remains dirty and has no native path until saved. Import from Fragmentoy
reads current authored state without saving or compiling it. A failed connection
or transfer is logged, not retried automatically. Generated Volume A channel bindings are skipped with a
warning because their interchange representation has not been verified.

Bundled video inputs are resolved from local `/media/a/` paths on import. Export supports the
`35c87bcb…` and `e81e818a…` WebM videos and the `c3a071ec…` and `3405e48f…` Ogg videos. IDs for the first
three appear in archived Shadertoy input records ([35c87bcb](https://huggingface.co/datasets/ilabai/3dcodeverse/blob/2e9b5e0de466320377d9e78fbffc838a473eb861/shadertoy/tf/tf2BzR/shader.json),
[e81e818a](https://huggingface.co/datasets/ilabai/3dcodeverse/blob/304b69d8580309ee9f0fd3736409d9057b00e75c/shadertoy/tf/tf2BWt/shader.json),
[c3a071ec](https://huggingface.co/datasets/ilabai/3dcodeverse/blob/2e9b5e0de466320377d9e78fbffc838a473eb861/shadertoy/Xc/Xc33zr/shader.json)).
The current Shadertoy editor reports MP4 paths for both Ogg assets, with the same stems and IDs
`4sX3Rn` and `4df3zn` respectively; Fragmentoy resolves them to its bundled Ogg copies.
Project-relative videos are omitted with a warning; the bridge never transfers or downloads local media.

## Firefox behavior

Popup offers Export to Fragmentoy on a ready Shadertoy editor and Import from Fragmentoy on any tab.
Both require the local bridge to be available. The background owns
the local connection and operation status even after popup closure. Import uses a new active /new tab,
stores the payload in extension session storage, waits for the actual editor and applies it once.
The user handles any captcha or login normally; the extension neither reloads nor interacts with it.
It never calls site HTTP APIs, reads cookies, intercepts requests, saves or publishes. Only normal
tab navigation and normal editor activity are allowed.

## Editor research (2026-12-08)

The MIT-licensed [Shadertoy unofficial plugin](https://github.com/patuwwy/ShaderToy-Chrome-Plugin/tree/a6418f3c4ee6c23f8fbcde563e6f2b6a459b5ba7)
reports the December 1 change from window globals to a closure-scoped controller. Its preload hooks
initWatchCapture(ShaderToyCtor) and prototype methods to acquire the controller; its export invokes
Save() (local serializer), and its import invokes Load(shader, false) followed by CompileLoaded().
The CodeMirror documents are available via mPass[].mDocs.getValue(). See app/shadertoy-preload.js,
app/shadertoy-plugin.js and CHANGELOG.md at that revision. These are source-derived hypotheses,
not a verified live contract. Isolate the hooks and preserve original behavior; no network APIs or
challenge handling. Only import into a new editor, retain the new draft identity, and never invoke
submission functions. If hooks are absent, log and report the limitation. Live verification is
deferred to the user. No live Shadertoy access or browser automation was performed.

## Verification and security

Automated C++ tests cover conversion, application session workflows and local WebSocket requests; JavaScript
tests exercise a mocked editor and delayed tab readiness. They do not prove that undocumented hooks work with
the live website or that its media identifiers remain stable. Owner verification in Firefox is still needed.
The endpoint listens only on loopback and checks the Firefox moz-extension Origin at handshake; this is not
authentication and does not prevent access by other local processes or extensions.
