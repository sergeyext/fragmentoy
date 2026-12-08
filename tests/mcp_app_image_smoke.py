#!/usr/bin/env python3
"""Linux/X11 GUI and MCP capture smoke test; run under an isolated X server.

Example: DISPLAY=:97 python3 tests/mcp_app_image_smoke.py cmake-build-debug/fragmentoy
The caller supplies a working X server and OpenGL context. No real settings are used.
"""

import ctypes
import http.client
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from mcp_smoke import decode_png


def main():
    binary = str(Path(sys.argv[1]).resolve())
    x = ctypes.CDLL("libX11.so.6")
    xtest = ctypes.CDLL("libXtst.so.6")
    x.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x.XOpenDisplay.restype = ctypes.c_void_p
    x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    x.XDefaultRootWindow.restype = ctypes.c_ulong
    x.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong),
                             ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)),
                             ctypes.POINTER(ctypes.c_uint)]
    x.XFetchName.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_char_p)]
    x.XFree.argtypes = [ctypes.c_void_p]
    x.XSetInputFocus.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
    x.XWarpPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
                              ctypes.c_uint, ctypes.c_uint, ctypes.c_int, ctypes.c_int]
    x.XResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_uint]
    x.XFlush.argtypes = [ctypes.c_void_p]
    xtest.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    xtest.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    x.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    x.XKeysymToKeycode.restype = ctypes.c_uint
    display = x.XOpenDisplay(None)
    assert display, "Cannot open X11 display"

    def find_window():
        root = x.XDefaultRootWindow(display)
        root_return, parent = ctypes.c_ulong(), ctypes.c_ulong()
        children, count = ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_uint()
        x.XQueryTree(display, root, ctypes.byref(root_return), ctypes.byref(parent),
                     ctypes.byref(children), ctypes.byref(count))
        result = None
        for i in range(count.value):
            name = ctypes.c_char_p()
            if x.XFetchName(display, children[i], ctypes.byref(name)) and name.value and b"Fragmentoy" in name.value:
                result = children[i]
            if name.value:
                x.XFree(name)
        if children:
            x.XFree(children)
        return result

    def click(window, xpos, ypos):
        x.XSetInputFocus(display, window, 1, 0)
        x.XWarpPointer(display, 0, window, 0, 0, 0, 0, xpos, ypos)
        x.XFlush(display)
        time.sleep(0.2)
        xtest.XTestFakeButtonEvent(display, 1, 1, 0)
        x.XFlush(display)
        time.sleep(0.1)
        xtest.XTestFakeButtonEvent(display, 1, 0, 0)
        x.XFlush(display)
        time.sleep(0.3)

    def toggle(window):
        click(window, 75, 10)
        click(window, 100, 55)

    def escape():
        key = x.XKeysymToKeycode(display, 0xff1b)
        xtest.XTestFakeKeyEvent(display, key, 1, 0)
        xtest.XTestFakeKeyEvent(display, key, 0, 0)
        x.XFlush(display)
        time.sleep(0.5)

    def save_shortcut():
        ctrl = x.XKeysymToKeycode(display, 0xffe3)
        key = x.XKeysymToKeycode(display, ord("s"))
        xtest.XTestFakeKeyEvent(display, ctrl, 1, 0)
        xtest.XTestFakeKeyEvent(display, key, 1, 0)
        xtest.XTestFakeKeyEvent(display, key, 0, 0)
        xtest.XTestFakeKeyEvent(display, ctrl, 0, 0)
        x.XFlush(display)
        time.sleep(0.5)

    def status_pixels(rows):
        # At 1200x720 the strip occupies the bottom margin and its left text is
        # outside the animated preview. Compare it without depending on fonts.
        return tuple(bytes(row[16 * 4:300 * 4]) for row in rows[688:704])

    with tempfile.TemporaryDirectory(prefix="fragmentoy-app-image-") as temporary:
        config = Path(temporary) / "fragmentoy" / "settings.json"
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        env = os.environ.copy()
        env.update(XDG_CONFIG_HOME=temporary, FRAGMENTOY_MCP_TOKEN="app-image-test-token")
        env.pop("WAYLAND_DISPLAY", None)
        process = None
        headers = {}

        def request(message):
            connection = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
            connection.request("POST", "/mcp", json.dumps(message), headers)
            response = connection.getresponse()
            data, session, status = response.read(), response.getheader("Mcp-Session-Id"), response.status
            connection.close()
            return status, session, json.loads(data) if data else None

        def start():
            nonlocal process, headers
            process = subprocess.Popen([binary, "--mcp", "--mcp-port", str(port)], env=env)
            headers = {"Authorization": "Bearer app-image-test-token", "Accept": "application/json, text/event-stream",
                       "Content-Type": "application/json"}
            for _ in range(100):
                if process.poll() is not None:
                    raise RuntimeError("Fragmentoy exited before startup")
                try:
                    status, session, _ = request({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {
                        "protocolVersion": "2025-03-26", "capabilities": {},
                        "clientInfo": {"name": "app-image-smoke", "version": "1"}}})
                    break
                except (OSError, ValueError):
                    time.sleep(0.05)
            else:
                raise RuntimeError("MCP listener did not start")
            assert status == 200 and session
            headers.update({"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-03-26"})
            assert request({"jsonrpc": "2.0", "method": "notifications/initialized"})[0] == 202
            for _ in range(100):
                window = find_window()
                if window:
                    x.XSetInputFocus(display, window, 1, 0)
                    x.XFlush(display)
                    time.sleep(1)
                    return window
                time.sleep(0.05)
            raise RuntimeError("Fragmentoy window did not appear")

        def stop():
            nonlocal process
            process.terminate()
            process.wait(timeout=5)
            process = None

        def call(name, arguments=None):
            status, _, response = request({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                            "params": {"name": name, "arguments": arguments or {}}})
            assert status == 200
            return response["result"]

        def tools():
            status, _, result = request({"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
            assert status == 200
            return {tool["name"]: tool for tool in result["result"]["tools"]}

        try:
            window = start()
            assert "get_app_image" not in tools()
            assert call("get_app_image").get("isError")
            assert not call("get_project")["structuredContent"]["dirty"]
            toggle(window)
            assert json.loads(config.read_text())["mcp"]["appImageEnabled"] is True
            schema = tools()["get_app_image"]["inputSchema"]
            assert schema["type"] == "object" and schema["additionalProperties"] is False
            assert call("get_app_image", {"unexpected": 1}).get("isError")
            assert not call("get_project")["structuredContent"]["dirty"]
            capture = call("get_app_image")
            width, height, rows = decode_png(capture["content"])
            assert (width, height) == (1200, 720)
            assert all(value == 255 for row in rows for value in row[3::4])
            assert len({bytes(row) for row in rows}) > 10
            status = status_pixels(rows)
            assert len({pixel for row in status for pixel in zip(row[0::4], row[1::4], row[2::4])}) > 2, \
                "Expected visible status text and separator"
            project_path = str(Path(temporary) / "status-project.json")
            assert not call("save_project", {"path": project_path}).get("isError")
            assert not call("get_project")["structuredContent"]["dirty"]
            assert status_pixels(decode_png(call("get_app_image")["content"])[2]) == status
            assert not call("open_project", {"path": project_path}).get("isError")
            assert not call("get_project")["structuredContent"]["dirty"]
            assert status_pixels(decode_png(call("get_app_image")["content"])[2]) == status
            toggle(window)
            assert "get_app_image" not in tools()
            assert not call("get_project")["structuredContent"]["dirty"]
            toggle(window)
            assert "get_app_image" in tools()
            assert status_pixels(decode_png(call("get_app_image")["content"])[2]) == status
            click(window, 575, 373)
            full_width, full_height, full_rows = decode_png(call("get_app_image")["content"])
            assert (full_width, full_height) == (1600, 1000)
            assert all(full_rows[y][xpos] == 0 for y in range(970, 990)
                       for xpos in range(16 * 4, 300 * 4) if xpos % 4 != 3), \
                "Fullscreen preview should have no status text"
            escape()
            width, height, restored_rows = decode_png(call("get_app_image")["content"])
            assert (width, height) == (1200, 720)
            assert status_pixels(restored_rows) == status
            original = call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"]
            long_source = "\n".join("// scroll test line " + str(i) for i in range(100)) + "\n" + original
            assert not call("set_shader_code", {"pass": "image", "code": long_source}).get("isError")
            _, _, before_scroll = decode_png(call("get_app_image")["content"])
            x.XWarpPointer(display, 0, window, 0, 0, 0, 0, 900, 300)
            x.XFlush(display)
            for _ in range(8):
                xtest.XTestFakeButtonEvent(display, 5, 1, 0)
                xtest.XTestFakeButtonEvent(display, 5, 0, 0)
            x.XFlush(display)
            time.sleep(0.5)
            _, _, after_scroll = decode_png(call("get_app_image")["content"])
            assert any(before_scroll[y][680 * 4:1100 * 4] != after_scroll[y][680 * 4:1100 * 4]
                       for y in range(100, 500)), "Editor did not scroll"
            mouse_shader = ("void mainImage(out vec4 c, in vec2 p) { "
                            "c = vec4(iMouse.xy / iResolution.xy, 0.0, 1.0); }")
            assert not call("set_shader_code", {"pass": "image", "code": mouse_shader}).get("isError")
            click(window, 630, 555)  # Compile button
            click(window, 100, 100)
            _, _, first_mouse = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            click(window, 400, 250)
            _, _, second_mouse = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            # Preview origin is (16,35), size 572x321; PNG is linear RGBA8.
            for rows, expected in ((first_mouse, (37, 204)), (second_mouse, (171, 85))):
                pixel = rows[len(rows) // 2][:4]
                assert all(abs(pixel[i] - expected[i]) <= 2 for i in range(2)), \
                    f"Unexpected preview mouse coordinates: {pixel!r}"
            click(window, 900, 300)
            _, _, editor_mouse = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            assert editor_mouse == second_mouse, "Editor input unexpectedly changed preview iMouse"
            assert not call("set_shader_code", {"pass": "image", "code": original}).get("isError")
            assert not call("compile").get("isError")
            save_shortcut()
            assert not call("get_project")["structuredContent"]["dirty"], "Save shortcut did not save"
            _, _, moving = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            time.sleep(0.5)
            _, _, later = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            assert moving != later, "Expected the default preview to animate before pausing"
            click(window, 60, 373)
            time.sleep(0.4)
            _, _, paused = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            paused_capture = call("get_app_image")
            assert not paused_capture.get("isError")
            assert decode_png(paused_capture["content"])[:2] == (1200, 720)
            time.sleep(0.5)
            _, _, still_paused = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            assert paused == still_paused, "Preview advanced during paused application capture"
            # Resizing checks actual framebuffer pixels.
            x.XResizeWindow(display, window, 900, 600)
            x.XFlush(display)
            time.sleep(0.5)
            width, height, _ = decode_png(call("get_app_image")["content"])
            assert (width, height) == (900, 600)
            time.sleep(0.3)
            width, height, _ = decode_png(call("get_app_image")["content"])
            assert (width, height) == (900, 600)
            assert not call("set_shader_code", {"pass": "image", "code":
                "void mainImage(out vec4 c, in vec2 p) { c=vec4(1,0,0,1); }"}).get("isError")
            _, _, before_modal = decode_png(call("get_app_image")["content"])
            # File > New prompts to save dirty edits; capture remains allowed while mutations are blocked.
            click(window, 30, 10)
            click(window, 40, 34)
            modal = call("get_app_image")
            assert not modal.get("isError")
            mw, mh, modal_rows = decode_png(modal["content"])
            assert (mw, mh) == (900, 600)
            assert call("set_shader_code", {"pass": "image", "code": "x"}).get("isError")
            assert any(before_modal[y][xpos] != modal_rows[y][xpos]
                       for y in range(260, 340) for xpos in range(350 * 4, 550 * 4))
            stop()
            window = start()
            assert "get_app_image" in tools()
            toggle(window)
            assert json.loads(config.read_text())["mcp"]["appImageEnabled"] is False
            assert "get_app_image" not in tools() and call("get_app_image").get("isError")
            stop()
            window = start()
            assert "get_app_image" not in tools()
            print("Application image GUI, modal, resize and persistence smoke passed")
        finally:
            if process is not None:
                stop()


if __name__ == "__main__":
    main()
