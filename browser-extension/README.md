# Fragmentoy Bridge for Firefox

Firefox 142 or later. This development version supports Firefox only. The native Fragmentoy bridge is not yet implemented. Use the test peer below for browser-side validation.

## Install in Firefox

1. Open `about:debugging#/runtime/this-firefox`.
2. Choose **Load Temporary Add-on** and select `browser-extension/manifest.json`.
3. For export, open a Shadertoy shader page. Reload a previously open shader tab once so the document-start editor adapter runs. Import is available from any tab when the local bridge is running.
4. Pin or open **Fragmentoy Bridge** from the extensions menu.

After changes, click **Reload** in about:debugging and reload the Shadertoy tab. Temporary add-ons are removed when Firefox exits. **Inspect** opens the extension background console; F12 on the shader tab opens the page console.

## Automated checks

From `browser-extension/`:

```sh
npm test                       # Node.js 22, no npm dependencies
npm run lint                   # Mozilla web-ext on PATH
npm run build                  # optional ZIP; tests excluded
```

`web-ext` is a development tool only. To install it separately, see https://extensionworkshop.com/documentation/develop/getting-started-with-web-ext/.

## Test without Fragmentoy

The optional Python test peer requires `websockets` 13 or later (tested with 16.0). Install in a virtual environment if needed:

```sh
python3 -m venv /tmp/fragmentoy-bridge-test
/tmp/fragmentoy-bridge-test/bin/pip install websockets==16.0
PYTHON=/tmp/fragmentoy-bridge-test/bin/python npm run test:wire
```

The wire test starts and stops its own peer on `127.0.0.1:18765`; do not run it while another bridge is listening.

For manual Firefox verification, instead run:

```sh
/tmp/fragmentoy-bridge-test/bin/python tests/mock_server.py
```

The peer initially serves a simple gradient shader; **Import from Fragmentoy** opens a new Shadertoy tab with that project. Complete any normal site challenge yourself. **Export to Fragmentoy** sends the current shader to the peer, which keeps the last export in memory. A subsequent import returns that project to a fresh tab. Optional `--fixture path.json` sets the initial project; `--output path.json` records the last exported JSON for diagnosis. Use only test projects: the mock does not implement production authentication, saving, UI or native conversion. Stop it with Ctrl+C.

The extension itself never calls Shadertoy HTTP APIs, handles captcha or publishes a shader. The site may load its ordinary assets. Only local WebSocket traffic and normal browser tab navigation are initiated by the extension. Unsupported features produce console warnings. Live editor hooks are not yet verified; see `../doc/BROWSER_BRIDGE.md` for the wire contract and research.
