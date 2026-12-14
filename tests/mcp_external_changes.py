#!/usr/bin/env python3
"""Exercise external reload through the production application and MCP.

Run with a working display and GL context. The temporary settings directory
keeps the user's application preferences untouched.
"""
import http.client
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess
import sys
import tempfile
import time


IMAGE = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0.25, 0.0, 0.0, 1.0); }\n"
IMAGE_EXTERNAL = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0.75, 0.0, 0.0, 1.0); }\n"
COMMON = "float sharedValue = 1.0;\n"
COMMON_LOCAL = "float sharedValue = 2.0;\n"


def make_project(directory, title):
    directory.mkdir(parents=True)
    (directory / "nested").mkdir()
    (directory / "nested" / "image.glsl").write_text(IMAGE, encoding="utf-8", newline="\n")
    (directory / "nested" / "common.glsl").write_text(COMMON, encoding="utf-8", newline="\n")
    manifest = {
        "format": "fragmentoy",
        "version": 3,
        "metadata": {"title": title},
        "passes": {
            "image": {"sourceFile": "nested/image.glsl", "channels": [None] * 4},
            "common": {"sourceFile": "nested/common.glsl"},
        },
    }
    project = directory / "project.json"
    project.write_text(json.dumps(manifest), encoding="utf-8")
    return project


class Client:
    def __init__(self, binary, directory, auto_load):
        config = directory / "config"
        settings_dir = config / ("Fragmentoy" if os.name == "nt" else "fragmentoy")
        settings_dir.mkdir(parents=True)
        (settings_dir / "settings.json").write_text(json.dumps({
            "version": 1,
            "mcp": {"appImageEnabled": False},
            "loadExternalChanges": auto_load,
        }), encoding="utf-8")
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            self.port = sock.getsockname()[1]
        token = secrets.token_urlsafe(24)
        env = dict(os.environ, FRAGMENTOY_MCP_TOKEN=token)
        env["LOCALAPPDATA" if os.name == "nt" else "XDG_CONFIG_HOME"] = str(config)
        self.process = subprocess.Popen([binary, "--mcp", "--mcp-port", str(self.port)], env=env)
        self.headers = {
            "Authorization": "Bearer " + token,
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        deadline = time.monotonic() + 15
        while True:
            if self.process.poll() is not None:
                raise RuntimeError("Fragmentoy exited before MCP startup")
            try:
                status, session, body = self.request({
                    "jsonrpc": "2.0", "id": 1, "method": "initialize",
                    "params": {"protocolVersion": "2025-03-26", "capabilities": {},
                               "clientInfo": {"name": "external-changes-test", "version": "1"}},
                })
                break
            except (ConnectionRefusedError, ConnectionResetError, OSError):
                if time.monotonic() >= deadline:
                    raise RuntimeError("MCP listener did not start")
                time.sleep(0.05)
        assert status == 200 and session, (status, body)
        self.headers.update({"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-03-26"})
        assert self.request({"jsonrpc": "2.0", "method": "notifications/initialized"})[0] == 202

    def request(self, data):
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        try:
            connection.request("POST", "/mcp", json.dumps(data), self.headers)
            response = connection.getresponse()
            return response.status, response.getheader("Mcp-Session-Id"), response.read()
        finally:
            connection.close()

    def call(self, name, arguments=None):
        status, _, body = self.request({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                        "params": {"name": name, "arguments": arguments or {}}})
        assert status == 200, (name, status, body)
        result = json.loads(body)["result"]
        assert not result.get("isError", False), (name, result)
        return result["structuredContent"]

    def modal_active(self):
        status, _, body = self.request({"jsonrpc": "2.0", "id": 4, "method": "tools/call",
                                        "params": {"name": "get_project", "arguments": {}}})
        assert status == 200, body
        result = json.loads(body)["result"]
        return result.get("isError", False) and "modal operation" in json.dumps(result)

    def close(self):
        self.process.terminate()
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait(timeout=10)


def wait_for(predicate, description):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError("Timed out waiting for " + description)


def assert_no_modal(client):
    # Observe for more than two watcher samples; any spurious modal blocks MCP.
    deadline = time.monotonic() + 2.0
    while time.monotonic() < deadline:
        client.call("get_project")
        time.sleep(0.1)


def main():
    binary = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="fragmentoy-external-") as temporary:
        root = Path(temporary)
        first = make_project(root / "first", "first")
        second = make_project(root / "second", "second")
        client = Client(binary, root / "auto", True)
        try:
            client.call("open_project", {"path": str(first)})
            client.call("set_shader_code", {"pass": "common", "code": COMMON_LOCAL})
            (first.parent / "nested" / "image.glsl").write_text(IMAGE_EXTERNAL, encoding="utf-8", newline="\n")
            wait_for(lambda: client.call("get_project")["project"]["passes"]["image"]["source"] == IMAGE_EXTERNAL,
                     "external source reload")
            state = client.call("get_project")
            assert state["dirty"] and state["project"]["passes"]["common"]["source"] == COMMON_LOCAL
            client.call("open_project", {"path": str(second), "discard_unsaved": True})
            (first.parent / "nested" / "image.glsl").write_text(IMAGE, encoding="utf-8", newline="\n")
            assert_no_modal(client)
            state = client.call("get_project")
            assert Path(state["path"]) == second and state["project"]["passes"]["image"]["source"] == IMAGE
            (second.parent / "nested" / "image.glsl").write_text(IMAGE_EXTERNAL, encoding="utf-8", newline="\n")
            wait_for(lambda: client.call("get_project")["project"]["passes"]["image"]["source"] == IMAGE_EXTERNAL,
                     "new project's external source reload")
            assert not client.call("get_project")["dirty"]
        finally:
            client.close()

        client = Client(binary, root / "manual", False)
        try:
            client.call("open_project", {"path": str(second)})
            client.call("set_shader_code", {"pass": "common", "code": COMMON_LOCAL})
            client.call("save_project")
            assert_no_modal(client)
            target = root / "saved-as.json"
            client.call("save_project", {"path": str(target)})
            assert_no_modal(client)
            state = client.call("get_project")
            assert Path(state["path"]) == target and not state["dirty"]
            assert state["project"]["passes"]["common"]["source"] == COMMON_LOCAL
            saved_manifest = json.loads(target.read_text(encoding="utf-8"))
            saved_source = target.parent / saved_manifest["passes"]["image"]["sourceFile"]
            saved_source.write_text(IMAGE, encoding="utf-8", newline="\n")
            wait_for(client.modal_active, "external change prompt after Save As")
        finally:
            client.close()
    print("External change MCP integration passed")


if __name__ == "__main__":
    main()
