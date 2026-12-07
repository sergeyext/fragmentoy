---
name: xvfb-gui
description: Verify Fragmentoy's Linux GUI and OpenGL behavior on an isolated Xvfb display, including real input and MCP smoke checks. Use when a task needs interactive GUI verification without disturbing the user's desktop; do not substitute it for platform-specific or real HiDPI testing.
---

# Fragmentoy GUI verification with Xvfb

Follow the task's constraints and the project's `AGENTS.md`. Use this workflow when real GUI interaction or composited framebuffer evidence is needed. Reuse the existing build and tests; do not create production-only hooks or change application settings, projects, or the user's active desktop for a test.

## Isolated display

- Check that `Xvfb`, the built application and the test's required X11/XTest libraries are available. A running X server alone does not prove that a usable OpenGL context exists: verify application startup and the relevant GL test. Report missing facilities as blockers or unrun checks, not passes.
- Start a dedicated Xvfb with GLX and a screen large enough for the test. Use `-displayfd` or otherwise choose a free display; do not connect to or stop an existing server. Disable TCP listening. Ensure the server actually started before running a test, and terminate and reap only processes started for the test, even on failure.
- Set `DISPLAY` for the test and unset `WAYLAND_DISPLAY` for the test process so GLFW uses the isolated X11 server. Use a temporary absolute `XDG_CONFIG_HOME`, temporary projects and a disposable MCP token/port when applicable. The application-image smoke test already sets its own isolated configuration and token.
- Sandbox restrictions may prevent X socket creation or localhost access. Inspect the actual error and use the available approval mechanism when appropriate; never treat failed display or network setup as an application failure without further evidence.
- The regular CTest suite also contains MCP tests that bind localhost, even when no GUI test is selected. Check whether the execution environment permits local sockets before the run; if sandbox restrictions block binding, rerun the affected tests with the available approval mechanism and report both outcomes.

From the repository root, an example for the existing capture test is:

```sh
work_dir=$(mktemp -d)
Xvfb -displayfd 3 -screen 0 1600x1000x24 +extension GLX -nolisten tcp 3>"$work_dir/display" >"$work_dir/xvfb.log" 2>&1 &
xvfb_pid=$!
trap 'kill "$xvfb_pid" 2>/dev/null; wait "$xvfb_pid" 2>/dev/null; rm -rf "$work_dir"' EXIT
attempt=0
while [ ! -s "$work_dir/display" ]; do
    if ! kill -0 "$xvfb_pid" 2>/dev/null || [ "$attempt" -ge 100 ]; then
        cat "$work_dir/xvfb.log"
        exit 1
    fi
    attempt=$((attempt + 1))
    sleep 0.1
done
display_number=$(cat "$work_dir/display")
env -u WAYLAND_DISPLAY DISPLAY=":$display_number" PYTHONDONTWRITEBYTECODE=1 \
    python3 tests/mcp_app_image_smoke.py cmake-build-debug/fragmentoy
```

Run this example in its own shell so its exit trap only owns the test server. Use the actual build path. `env -u` is available on the Linux target. The script sends real pointer events: use it only on the dedicated display. For other MCP regressions, consult `doc/MCP.md` and run `tests/mcp_smoke.py` as relevant.

## Input and evidence

The existing GUI smoke test demonstrates `XSetInputFocus`, `XWarpPointer` in window-local coordinates and XTest button events. XWayland input on a scaled desktop was unreliable in prior checks; an isolated Xvfb made those clicks reproducible. Check the resulting UI or observable behavior after each action rather than assuming a click succeeded. Coordinates are test-specific and must be checked against the current UI; do not copy them into unrelated tests.

A bare Xvfb has no window manager. Start a separate window manager such as IceWM on the isolated display only when the task needs window-manager behavior, such as minimizing; locate the client window appropriately when it is reparented. Stop the manager afterward. Do not rely on a fixed delay or window title alone when the behavior under test offers a better readiness signal.

For capture tasks, verify actual ImageContent and decode the PNG, dimensions and relevant pixels; inspect the captured image when visual content matters. A successful HTTP call or a nonuniform image alone does not prove that a particular control, modal, orientation or state is present. Check pause using an observable changing value before pausing and a stable value afterward. Exercise errors and cancellation where relevant without adding bypasses to production.

Report commands and passed, failed and unrun checks. Xvfb verifies the tested Linux/X11 and GL setup; it does not establish real monitor scaling or HiDPI behavior, Windows behavior, another driver's behavior, or visual rendering by an MCP model client. Distinguish simulated window resizing from real HiDPI and protocol decoding from a human visual inspection.
