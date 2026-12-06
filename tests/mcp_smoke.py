#!/usr/bin/env python3
"""Exercise a disposable Fragmentoy instance over MCP. Requires a working GUI/GL session."""
import argparse
import http.client
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", help="path to the Fragmentoy executable")
    args = parser.parse_args()
    binary = str(Path(args.binary).resolve())
    token = secrets.token_urlsafe(24)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    env = dict(os.environ, FRAGMENTOY_MCP_TOKEN=token)
    process = subprocess.Popen([binary, "--mcp", "--mcp-port", str(port)], env=env)
    headers = {"Authorization": "Bearer " + token, "Content-Type": "application/json",
               "Accept": "application/json, text/event-stream"}

    def request(method, data=None, extra=None):
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        connection.request(method, "/mcp", json.dumps(data) if data is not None else None,
                           headers if extra is None else extra)
        response = connection.getresponse()
        body = response.read()
        info = response.status, response.getheader("Mcp-Session-Id"), body
        connection.close()
        return info

    def call(name, arguments=None, error=False):
        status, _, body = request("POST", {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                            "params": {"name": name, "arguments": arguments or {}}})
        assert status == 200, (name, status, body)
        result = json.loads(body)["result"]
        assert result.get("isError", False) == error, (name, result)
        return result

    try:
        for _ in range(200):
            if process.poll() is not None:
                raise RuntimeError("Fragmentoy exited before MCP startup")
            try:
                status, session, body = request("POST", {"jsonrpc": "2.0", "id": 1,
                    "method": "initialize", "params": {"protocolVersion": "2025-03-26", "capabilities": {},
                    "clientInfo": {"name": "fragmentoy-smoke", "version": "1"}}})
                break
            except (ConnectionRefusedError, ConnectionResetError):
                time.sleep(0.05)
        else:
            raise RuntimeError("MCP listener did not start")
        assert status == 200 and session, (status, body)
        headers.update({"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-03-26"})
        assert request("POST", {"jsonrpc": "2.0", "method": "notifications/initialized"})[0] == 202
        for method in ("GET", "DELETE", "POST"):
            assert request(method, extra={"Mcp-Session-Id": session})[0] == 401
        assert request("POST", extra={**headers, "Authorization": "Bearer wrong"})[0] == 401
        assert request("POST", extra={**headers, "Origin": "https://invalid.example"})[0] == 400
        assert request("POST", extra={**headers, "Host": "invalid.example"})[0] == 403
        status, _, body = request("POST", {"jsonrpc": "2.0", "id": 2, "method": "tools/list"})
        assert status == 200 and {t["name"] for t in json.loads(body)["result"]["tools"]} >= {
            "open_project", "reload_project", "save_project", "get_project", "set_shader_code", "compile"}
        call("save_project", error=True)
        call("reload_project", error=True)
        call("reload_project", {"discard_unsaved": "true"}, error=True)
        call("reload_project", {"path": "/tmp/anything"}, error=True)
        with tempfile.TemporaryDirectory(prefix="fragmentoy-mcp-") as directory:
            path = str(Path(directory) / "проект.json")
            copy = str(Path(directory) / "copy.json")
            call("save_project", {"path": path})
            call("open_project", {"path": path})
            code = "void mainImage(out vec4 c, in vec2 p) { c=vec4(0,1,0,1); }"
            call("set_shader_code", {"pass": "image", "code": code})
            snapshot = call("get_project")["structuredContent"]
            assert snapshot["dirty"] and snapshot["project"]["passes"]["image"]["source"] == code
            call("open_project", {"path": path}, error=True)
            assert call("compile")["structuredContent"]["success"]
            call("save_project", {"path": copy})
            call("open_project", {"path": copy})
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == code
            bad = "void mainImage(out vec4 c, in vec2 p) {\n broken\n}"
            call("set_shader_code", {"pass": "image", "code": bad})
            result = call("compile")["structuredContent"]
            assert not result["success"] and result["raw_diagnostic"] and result["diagnostics"]
            call("set_shader_code", {"pass": "common", "code": "x"}, error=True)
            call("open_project", {"path": copy, "discard_unsaved": True})
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == code
            manifest = json.loads(Path(copy).read_text())
            source_path = Path(copy).parent / manifest["passes"]["image"]["sourceFile"]
            source_path.write_text(bad)
            call("reload_project")
            assert not call("compile")["structuredContent"]["success"]
            external = "void mainImage(out vec4 c, in vec2 p) { c=vec4(1); }"
            source_path.write_text(external)
            manifest["metadata"]["title"] = "external title"
            Path(copy).write_text(json.dumps(manifest))
            call("reload_project")
            snapshot = call("get_project")["structuredContent"]
            assert snapshot["project"]["passes"]["image"]["source"] == external
            assert snapshot["project"]["metadata"]["title"] == "external title" and not snapshot["dirty"]
            assert call("compile")["structuredContent"]["success"]
            call("set_shader_code", {"pass": "image", "code": code})
            call("reload_project", error=True)
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == code
            call("reload_project", {"discard_unsaved": True})
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == external
        print("MCP HTTP smoke passed: authentication, workflow, errors and dirty discard")
    finally:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            raise RuntimeError("Fragmentoy did not terminate")


if __name__ == "__main__":
    main()
