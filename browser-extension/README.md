# Fragmentoy Bridge for Firefox

Firefox 142 or later. Open `about:debugging#/runtime/this-firefox`, choose **Load Temporary Add-on** and select this directory's `manifest.json`. Use **Reload** after updating. Temporary add-ons are removed when Firefox exits. **Inspect** opens the background console. The toolbar popup is enabled on Shadertoy only, with a local Fragmentoy bridge running on port 18765.

Run `npm test` (Node 22), `npm run lint`, `npm run build` (Mozilla web-ext installed separately on PATH). See `../doc/BROWSER_BRIDGE.md` for the protocol. No additional site HTTP requests or automatic publication. Native integration and real Firefox/Shadertoy validation are separate tasks.
