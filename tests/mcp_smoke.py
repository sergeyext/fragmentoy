#!/usr/bin/env python3
"""Exercise a disposable Fragmentoy instance over MCP. Requires a working GUI/GL session."""
import argparse
import base64
import http.client
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import tempfile
import time
import zlib



def decode_png(content):
    """Decode the 8-bit RGBA PNG response independently of the application encoder."""
    assert len(content) == 1 and content[0]["type"] == "image"
    assert content[0]["mimeType"] == "image/png"
    png = base64.b64decode(content[0]["data"], validate=True)
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    offset, compressed, dimensions = 8, bytearray(), None
    while offset < len(png):
        length = struct.unpack_from(">I", png, offset)[0]
        kind = png[offset + 4:offset + 8]
        data = png[offset + 8:offset + 8 + length]
        assert len(data) == length
        assert zlib.crc32(kind + data) == struct.unpack_from(">I", png, offset + 8 + length)[0]
        offset += 12 + length
        if kind == b"IHDR":
            width, height, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", data)
            assert (depth, color, compression, filtering, interlace) == (8, 6, 0, 0, 0)
            dimensions = width, height
        elif kind == b"IDAT":
            compressed.extend(data)
        elif kind == b"IEND":
            break
    assert dimensions is not None
    width, height = dimensions
    raw = zlib.decompress(compressed)
    stride = width * 4
    assert len(raw) == (stride + 1) * height
    rows, previous = [], bytearray(stride)
    for y in range(height):
        filter_type = raw[y * (stride + 1)]
        row = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            left = row[x - 4] if x >= 4 else 0
            above = previous[x]
            upper_left = previous[x - 4] if x >= 4 else 0
            if filter_type == 1:
                predictor = left
            elif filter_type == 2:
                predictor = above
            elif filter_type == 3:
                predictor = (left + above) // 2
            elif filter_type == 4:
                p = left + above - upper_left
                distances = (abs(p - left), abs(p - above), abs(p - upper_left))
                predictor = (left, above, upper_left)[distances.index(min(distances))]
            else:
                assert filter_type == 0
                predictor = 0
            row[x] = (row[x] + predictor) & 255
        rows.append(row)
        previous = row
    return width, height, rows

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", help="path to the Fragmentoy executable")
    args = parser.parse_args()
    binary = str(Path(args.binary).resolve())
    token = secrets.token_urlsafe(24)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    config = tempfile.TemporaryDirectory(prefix="fragmentoy-mcp-config-")
    env = dict(os.environ, FRAGMENTOY_MCP_TOKEN=token)
    env["LOCALAPPDATA" if os.name == "nt" else "XDG_CONFIG_HOME"] = config.name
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
        tools = {tool["name"]: tool for tool in json.loads(body)["result"]["tools"]}
        schema = tools["control_passes"]["inputSchema"]
        assert schema["additionalProperties"] is False
        assert schema["properties"]["action"]["default"] == "list"
        assert call("control_passes")["structuredContent"] == {"success": True, "passes": ["image"]}
        for invalid in ({"pass": "image"}, {"action": "add"}, {"action": "list", "pass": "image"},
                        {"action": None}, {"action": "ADD", "pass": "common"},
                        {"action": "add", "pass": "CubeA"}, {"extra": 1},
                        {"action": "add", "pass": "common", "extra": 1}):
            call("control_passes", invalid, error=True)
        call("control_passes", {"action": "add", "pass": "image"}, error=True)
        call("control_passes", {"action": "remove", "pass": "image"}, error=True)
        for name in ("common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA"):
            result = call("control_passes", {"action": "add", "pass": name})["structuredContent"]
            assert name in result["passes"]
            call("control_passes", {"action": "add", "pass": name}, error=True)
        assert call("control_passes")["structuredContent"]["passes"] == [
            "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "image"]
        state = call("get_project")["structuredContent"]
        assert state["dirty"] and set(state["project"]["passes"]) == {
            "common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA", "image"}
        assert len({p["sourceFile"] for p in state["project"]["passes"].values()}) == 7
        root = Path(__file__).resolve().parents[1]
        passes = state["project"]["passes"]
        assert passes["common"]["source"] == ""
        assert passes["cubeA"]["source"] == (root / "resources/default_project/cube-a.glsl").read_bytes().decode("utf-8")
        for name in ("bufferA", "bufferB", "bufferC", "bufferD"):
            assert passes[name]["source"] == (root / "resources/default_project/default_buffer.glsl").read_bytes().decode("utf-8")
        for name in ("bufferA", "bufferB", "bufferC", "bufferD", "cubeA"):
            assert passes[name]["channels"] == [None] * 4
        channel_schema = tools["control_channel"]["inputSchema"]
        assert channel_schema["required"] == ["pass", "channel"]
        assert channel_schema["properties"]["action"]["default"] == "get"
        base = {"pass": "image", "channel": 0}
        def channel_call(**kwargs):
            return call("control_channel", {**base, **kwargs})["structuredContent"]
        assert channel_call()["source"] == {"type": "none"}
        before_invalid = call("get_project")["structuredContent"]
        for invalid in ({"channel": True}, {"channel": 4}, {"channel": 1.5}, {"channel": 10**40},
                        {"pass": "common"}, {"pass": "BufferA"}, {"action": None},
                        {"action": "get", "source": None}, {"action": "remove", "sampler": {}},
                        {"action": "set"}, {"action": "set", "sampler": {}},
                        {"action": "set", "sampler": {"wrap": "clamp"}},
                        {"action": "set", "sampler": {"flipY": True}},
                        {"action": "set", "sampler": {"anisotropy": True}},
                        {"action": "set", "sampler": {"anisotropy": 17}},
                        {"action": "set", "source": {"type": "buffer", "buffer": "a"}},
                        {"action": "set", "source": {"type": "texture2d", "asset": {"id": "x", "path": "x"}}}):
            call("control_channel", {**base, **invalid}, error=True)
        assert call("get_project")["structuredContent"] == before_invalid
        buffer_source = {"type": "buffer", "buffer": "A"}
        result = channel_call(action="set", source=buffer_source,
                              sampler={"repeat": False, "filter": "mipmap", "anisotropy": 16})
        assert result["source"] == buffer_source
        assert result["sampler"] == {"repeat": False, "filter": "mipmap", "anisotropy": 16}
        result = channel_call(action="set", sampler={"filter": "nearest"})
        assert result["sampler"] == {"repeat": False, "filter": "nearest", "anisotropy": 16}
        snapshot = call("get_project")["structuredContent"]
        call("control_channel", {**base, "action": "set", "source": {"type": "cubeA"},
                                 "sampler": {"repeat": False}}, error=True)
        assert call("get_project")["structuredContent"] == snapshot
        result = channel_call(action="set", source={"type": "cubeA"}, sampler={})
        assert result["sampler"] == {"filter": "nearest", "anisotropy": 16}
        assert channel_call(action="set", source={"type": "keyboard"})["sampler"] == {}
        assert channel_call(action="remove")["sampler"] == {}
        assert channel_call(action="remove")["source"] == {"type": "none"}
        result = channel_call(action="set", source=buffer_source)
        assert result["sampler"] == {"repeat": False, "filter": "nearest", "anisotropy": 16}
        catalog = json.loads((root / "resources/assets.json").read_text())
        for kind, category in (("texture2d", "textures"), ("cubemap", "cubemaps"), ("volume", "volumes")):
            asset_id = next(iter(catalog[category]))
            result = channel_call(action="set", source={"type": kind, "asset": {"id": asset_id}})
            assert result["source"] == {"type": kind, "asset": {"id": asset_id}}
            assert set(result["sampler"]) == ({"filter", "anisotropy"} if kind == "cubemap" else
                                             {"repeat", "filter", "anisotropy"})
        channel_call(action="set", source=buffer_source,
                     sampler={"repeat": True, "filter": "linear", "anisotropy": 1})
        channel_call(action="remove")
        for name in ("common", "bufferA", "bufferB", "bufferC", "bufferD", "cubeA"):
            call("control_passes", {"action": "remove", "pass": name})
            call("control_passes", {"action": "remove", "pass": name}, error=True)
        assert call("control_passes")["structuredContent"]["passes"] == ["image"]
        # Keep Common invalid while exercising Sound so no audio device is opened.
        call("control_passes", {"action": "add", "pass": "common"})
        call("set_shader_code", {"pass": "common", "code": "invalid GLSL"})
        assert not call("compile")["structuredContent"]["success"]
        result = call("control_passes", {"action": "add", "pass": "sound"})["structuredContent"]
        assert result["passes"] == ["common", "sound", "image"]
        state = call("get_project")["structuredContent"]["project"]["passes"]["sound"]
        assert state["sourceFile"] == "sound.glsl" and state["channels"] == [None] * 4
        assert state["source"] == (root / "resources/default_project/sound.glsl").read_bytes().decode("utf-8")
        call("control_channel", {"pass": "sound", "channel": 2, "action": "set",
                                 "source": {"type": "keyboard"}})
        assert call("control_channel", {"pass": "sound", "channel": 2})["structuredContent"]["source"] == {
            "type": "keyboard"}
        call("control_channel", {"pass": "image", "channel": 0, "action": "set",
                                 "source": {"type": "sound"}}, error=True)
        call("get_buffer_image", {"buffer": "sound"}, error=True)
        call("set_shader_code", {"pass": "sound", "code": "bad sound"})
        assert call("get_project")["structuredContent"]["project"]["passes"]["sound"]["source"] == "bad sound"
        call("control_passes", {"action": "remove", "pass": "common"})
        result = call("compile")["structuredContent"]
        assert not result["success"] and any(item["source"] == "sound" for item in result["diagnostics"])
        # Exercise the generated volume through the same commands while Sound is enabled.
        call("set_shader_code", {"pass": "sound", "code": "bad sound"})
        result = call("control_passes", {"action": "add", "pass": "volumeA"})["structuredContent"]
        assert result["passes"] == ["volumeA", "sound", "image"]
        call("control_passes", {"action": "add", "pass": "volumeA"}, error=True)
        volume = call("get_project")["structuredContent"]["project"]["passes"]["volumeA"]
        assert volume["sourceFile"] == "volume-a.glsl" and volume["channels"] == [None] * 4
        assert volume["source"] == (root / "resources/default_project/volume-a.glsl").read_bytes().decode("utf-8")
        for name in ("bufferA", "cubeA"):
            call("control_passes", {"action": "add", "pass": name})
        assert call("control_passes")["structuredContent"]["passes"] == [
            "bufferA", "cubeA", "volumeA", "sound", "image"]
        for name in ("bufferA", "cubeA", "volumeA", "sound", "image"):
            result = call("control_channel", {"pass": name, "channel": 0, "action": "set",
                "source": {"type": "volumeA"}, "sampler": {"repeat": False, "filter": "mipmap",
                "anisotropy": 16}})["structuredContent"]
            assert result["source"] == {"type": "volumeA"}
            assert result["sampler"] == {"repeat": False, "filter": "mipmap", "anisotropy": 16}
        volume_asset = next(iter(catalog["volumes"]))
        texture_asset = next(iter(catalog["textures"]))
        cube_asset = next(iter(catalog["cubemaps"]))
        for source in ({"type": "none"}, {"type": "keyboard"}, {"type": "buffer", "buffer": "A"},
                       {"type": "cubeA"}, {"type": "volumeA"},
                       {"type": "texture2d", "asset": {"id": texture_asset}},
                       {"type": "cubemap", "asset": {"id": cube_asset}},
                       {"type": "volume", "asset": {"id": volume_asset}}):
            result = call("control_channel", {"pass": "volumeA", "channel": 1, "action": "set",
                          "source": source})["structuredContent"]
            assert result["source"] == source
        snapshot = call("get_project")["structuredContent"]
        for source in ({"type": "volumeA", "buffer": "A"},
                       {"type": "volumeA", "asset": {"id": "x"}}):
            call("control_channel", {"pass": "volumeA", "channel": 1, "action": "set", "source": source}, error=True)
        call("control_channel", {"pass": "volumeA", "channel": 0, "action": "set",
             "sampler": {"flipY": True}}, error=True)
        assert call("get_project")["structuredContent"] == snapshot
        call("get_buffer_image", {"buffer": "volumeA"}, error=True)
        call("set_shader_code", {"pass": "volumeA", "code": "bad volume"})
        diagnostic = call("compile")["structuredContent"]
        assert not diagnostic["success"] and any(item["source"] == "volumeA" for item in diagnostic["diagnostics"])
        call("control_passes", {"action": "remove", "pass": "volumeA"})
        for name in ("bufferA", "cubeA", "sound", "image"):
            state = call("control_channel", {"pass": name, "channel": 0})["structuredContent"]
            assert state["source"] == {"type": "none"}
        call("control_channel", {"pass": "image", "channel": 0, "action": "set",
             "source": {"type": "volumeA"}}, error=True)
        for name in ("bufferA", "cubeA"):
            call("control_passes", {"action": "remove", "pass": name})
        call("control_passes", {"action": "remove", "pass": "sound"})
        assert tools["set_shader_code"]["inputSchema"]["properties"]["pass"]["enum"] == [
            "image", "bufferA", "bufferB", "bufferC", "bufferD", "common", "cubeA", "volumeA", "sound"]
        schema = tools["get_buffer_image"]["inputSchema"]
        assert schema["required"] == ["buffer"] and schema["additionalProperties"] is False
        assert schema["properties"]["buffer"]["enum"] == ["image", "bufferA", "bufferB", "bufferC", "bufferD"]
        assert schema["properties"]["scale"]["exclusiveMinimum"] == 0
        assert schema["properties"]["scale"]["maximum"] == 1
        assert schema["properties"]["scale"]["default"] == 1
        for invalid in ({}, {"buffer": "Image"}, {"buffer": None}, {"buffer": "image", "extra": 1},
                        *({"buffer": "image", "scale": value} for value in (0, -1, 1.1, "0.5", True, None))):
            call("get_buffer_image", invalid, error=True)
        call("save_project", error=True)
        call("reload_project", error=True)
        call("reload_project", {"discard_unsaved": "true"}, error=True)
        call("reload_project", {"path": "/tmp/anything"}, error=True)
        with tempfile.TemporaryDirectory(prefix="fragmentoy-mcp-") as directory:
            path = str(Path(directory) / "проект.json")
            copy = str(Path(directory) / "copy.json")
            call("save_project", {"path": path})
            saved_manifest = json.loads(Path(path).read_text())
            assert saved_manifest["version"] == 3
            for saved_pass in saved_manifest["passes"].values():
                assert "sourceFile" in saved_pass and "source" not in saved_pass
                assert (Path(path).parent / saved_pass["sourceFile"]).is_file()
            call("open_project", {"path": path})
            files_before = {p.relative_to(directory): p.read_bytes()
                            for p in Path(directory).rglob("*") if p.is_file()}
            call("control_passes", {"action": "add", "pass": "bufferA"})
            assert call("get_project")["structuredContent"]["dirty"]
            assert {p.relative_to(directory): p.read_bytes() for p in Path(directory).rglob("*")
                    if p.is_file()} == files_before
            call("control_passes", {"action": "remove", "pass": "bufferA"})
            assert not call("get_project")["structuredContent"]["dirty"]
            assert {p.relative_to(directory): p.read_bytes() for p in Path(directory).rglob("*")
                    if p.is_file()} == files_before
            channel_base = {"pass": "image", "channel": 2}
            before = call("get_project")["structuredContent"]
            assert call("control_channel", channel_base)["structuredContent"]["source"] == {"type": "none"}
            call("control_channel", {**channel_base, "action": "remove"})
            assert call("get_project")["structuredContent"] == before
            call("control_channel", {**channel_base, "action": "set",
                "source": {"type": "texture2d", "asset": {"path": "missing.png"}}}, error=True)
            assert call("get_project")["structuredContent"] == before
            sample = next((root / "resources/textures").iterdir())
            (Path(directory) / "sample.png").write_bytes(sample.read_bytes())
            external = {"type": "texture2d", "asset": {"path": "sample.png"}}
            result = call("control_channel", {**channel_base, "action": "set", "source": external})
            assert result["structuredContent"]["source"] == external
            call("control_channel", {**channel_base, "action": "remove"})
            assert not call("get_project")["structuredContent"]["dirty"]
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

            # Exercise a hand-authored v3 project, custom paths and external assets.
            root = Path(directory) / "fixture"
            (root / "shaders").mkdir(parents=True)
            (root / "textures").mkdir()
            (root / "textures" / "pixel.ppm").write_bytes(b"P6\n1 1\n255\n\x12\x34\x56")
            paths = {"image": "shaders/main.glsl", "common": "shaders/shared.glsl",
                     "bufferA": "shaders/first.glsl", "bufferC": "shaders/third.glsl"}
            sources = {"image": code, "common": "float fixtureValue = 1.0;\n",
                       "bufferA": code, "bufferC": code}
            for name, relative in paths.items():
                (root / relative).write_text(sources[name], encoding="utf-8", newline="\n")
            channels = [None, None, None, None]
            manifest = {"format": "fragmentoy", "version": 3,
                        "metadata": {"title": "Fixture", "author": "Artist", "createdDate": "2026-01-02"},
                        "passes": {name: {"sourceFile": relative} for name, relative in paths.items()}}
            for name in ("image", "bufferA", "bufferC"):
                manifest["passes"][name]["channels"] = list(channels)
            manifest["passes"]["image"]["channels"][0] = {
                "type": "texture2d", "asset": {"path": "textures/pixel.ppm"}}
            original = root / "fixture.json"
            original.write_text(json.dumps(manifest))
            tracked = [original] + [root / value for value in paths.values()]
            original_bytes = {file: file.read_bytes() for file in tracked}
            call("open_project", {"path": str(original)})
            state = call("get_project")["structuredContent"]
            assert state["project"]["metadata"]["title"] == "Fixture" and not state["dirty"]
            for name, relative in paths.items():
                assert state["project"]["passes"][name]["sourceFile"] == relative
                assert state["project"]["passes"][name]["source"] == sources[name]
            assert "bufferB" not in state["project"]["passes"] and "bufferD" not in state["project"]["passes"]
            assert state["project"]["passes"]["image"]["channels"][0]["asset"]["path"] == "textures/pixel.ppm"
            call("set_shader_code", {"pass": "image", "code": external})
            assert call("get_project")["structuredContent"]["dirty"]
            assert {file: file.read_bytes() for file in tracked} == original_bytes
            assert call("compile")["structuredContent"]["success"]
            same = root / "same.json"
            call("save_project", {"path": str(same)})
            assert {file: file.read_bytes() for file in tracked} == original_bytes
            same_manifest = json.loads(same.read_text())
            assert same_manifest["format"] == "fragmentoy" and same_manifest["version"] == 3
            assert set(same_manifest["passes"]) == set(paths)
            for name in paths:
                saved_pass = same_manifest["passes"][name]
                assert "sourceFile" in saved_pass and "source" not in saved_pass
                saved_source = root / saved_pass["sourceFile"]
                assert saved_source.resolve() != (root / paths[name]).resolve()
                assert saved_source.read_text() == (external if name == "image" else sources[name])
            call("open_project", {"path": str(same)})
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == external
            changed_common = "float fixtureValue = 2.0;\n"
            call("set_shader_code", {"pass": "common", "code": changed_common})
            call("save_project")
            call("open_project", {"path": str(same)})
            assert call("get_project")["structuredContent"]["project"]["passes"]["common"]["source"] == changed_common
            assert {file: file.read_bytes() for file in tracked} == original_bytes
            other_dir = root / "other"
            other_dir.mkdir()
            other = other_dir / "copy.json"
            call("save_project", {"path": str(other)})
            other_manifest = json.loads(other.read_text())
            asset = other_manifest["passes"]["image"]["channels"][0]["asset"]["path"]
            assert (other_dir / asset).resolve() == (root / "textures" / "pixel.ppm").resolve()
            call("open_project", {"path": str(other)})
            call("set_shader_code", {"pass": "image", "code": code})
            call("save_project")
            assert {file: file.read_bytes() for file in tracked} == original_bytes
            assert (root / same_manifest["passes"]["image"]["sourceFile"]).read_text() == external
            conflict_dir = root / "conflict.json.sources"
            conflict_dir.mkdir()
            conflict = conflict_dir / "image.glsl"
            conflict.write_text("unrelated")
            call("save_project", {"path": str(root / "conflict.json")}, error=True)
            assert conflict.read_text() == "unrelated" and not (root / "conflict.json").exists()
            assert Path(call("get_project")["structuredContent"]["path"]) == other

            # Disk edits are invisible until reload. Failure retains unsaved state.
            other_source = other_dir / other_manifest["passes"]["image"]["sourceFile"]
            other_source.write_text(bad)
            assert call("compile")["structuredContent"]["success"]
            assert call("get_project")["structuredContent"]["project"]["passes"]["image"]["source"] == code
            call("reload_project")
            result = call("compile")["structuredContent"]
            assert not result["success"] and result["raw_diagnostic"] and result["diagnostics"]
            call("set_shader_code", {"pass": "image", "code": external})
            call("reload_project", error=True)
            before_failure = call("get_project")["structuredContent"]
            other_source.unlink()
            other_bytes = other.read_bytes()
            call("reload_project", {"discard_unsaved": True}, error=True)
            assert call("get_project")["structuredContent"] == before_failure and other.read_bytes() == other_bytes
            other_source.write_text(code)
            other.write_text("not json")
            call("reload_project", {"discard_unsaved": True}, error=True)
            assert call("get_project")["structuredContent"] == before_failure and other.read_text() == "not json"
            other.write_bytes(other_bytes)
            other_manifest["metadata"]["title"] = "changed externally"
            other.write_text(json.dumps(other_manifest))
            call("reload_project", {"discard_unsaved": True})
            state = call("get_project")["structuredContent"]
            assert not state["dirty"] and state["project"]["metadata"]["title"] == "changed externally"
            assert state["project"]["passes"]["image"]["source"] == code
            assert call("compile")["structuredContent"]["success"]
            # A separate capture fixture has no bundled assets and no selected buffer tabs.
            capture_root = Path(directory) / "capture"
            capture_root.mkdir()
            capture_sources = {
                "image": """void mainImage(out vec4 c, in vec2 p) {
                    c=vec4(p.x < iResolution.x/2.0 ? 0.2 : 0.8,
                           p.y < iResolution.y/2.0 ? 0.1 : 0.9, 0.4, 0.0);
                }""",
                "bufferA": "void mainImage(out vec4 c, in vec2 p) { c=vec4(0.2,-1.0,2.0,0.0); }",
                "bufferB": "void mainImage(out vec4 c, in vec2 p) { c=vec4(0.4,-1.0,2.0,0.0); }",
                "bufferC": "void mainImage(out vec4 c, in vec2 p) { c=vec4(0.6,-1.0,2.0,0.0); }",
                "bufferD": "void mainImage(out vec4 c, in vec2 p) { c=vec4(0.8,-1.0,2.0,0.0); }",
            }
            capture_passes = {}
            for name, source in capture_sources.items():
                (capture_root / (name + ".glsl")).write_text(source)
                capture_passes[name] = {"sourceFile": name + ".glsl", "channels": [None] * 4}
            capture_path = capture_root / "fixture.json"
            capture_path.write_text(json.dumps({"format": "fragmentoy", "version": 3,
                "metadata": {"title": "Capture fixture"}, "passes": capture_passes}))
            call("open_project", {"path": str(capture_path), "discard_unsaved": True})
            assert call("compile")["structuredContent"]["success"]

            def wait_for_capture(name):
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline:
                    status, _, body = request("POST", {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                        "params": {"name": "get_buffer_image", "arguments": {"buffer": name}}})
                    assert status == 200
                    result = json.loads(body)["result"]
                    if not result.get("isError", False):
                        return decode_png(result["content"])
                    time.sleep(0.05)
                raise AssertionError("No completed render target: " + name)

            width, height, rows = wait_for_capture("image")
            assert width >= 4 and height >= 4
            def pixel(rows, x, y):
                return tuple(rows[y][x * 4:x * 4 + 4])
            def expect_pixel(actual, expected):
                assert all(abs(a - b) <= 1 for a, b in zip(actual, expected)), (actual, expected)
            expect_pixel(pixel(rows, 0, 0), (51, 230, 102, 255))
            expect_pixel(pixel(rows, width - 1, height - 1), (204, 26, 102, 255))
            for index, name in enumerate(("bufferA", "bufferB", "bufferC", "bufferD"), 1):
                w, h, buffer_rows = wait_for_capture(name)
                assert (w, h) == (width, height)
                expect_pixel(pixel(buffer_rows, 0, 0), (index * 51, 0, 255, 255))
                reduced = decode_png(call("get_buffer_image", {"buffer": name, "scale": 0.5})["content"])
                assert reduced[:2] == (max(1, width // 2), max(1, height // 2))
                expect_pixel(pixel(reduced[2], 0, 0), (index * 51, 0, 255, 255))
            for scale in (1.0, 0.5, 0.73, 0.000001):
                w, h, scaled = decode_png(call("get_buffer_image", {"buffer": "image", "scale": scale})["content"])
                assert (w, h) == (max(1, int(width * scale)), max(1, int(height * scale)))
                if w >= 4 and h >= 4:
                    expect_pixel(pixel(scaled, 0, 0), (51, 230, 102, 255))
                    expect_pixel(pixel(scaled, w - 1, h - 1), (204, 26, 102, 255))
                assert all(row[i] == 255 for row in scaled for i in range(3, len(row), 4))
            call("set_shader_code", {"pass": "image", "code": "invalid shader"})
            assert not call("compile")["structuredContent"]["success"]
            w, h, retained = decode_png(call("get_buffer_image", {"buffer": "image"})["content"])
            assert (w, h) == (width, height)
            expect_pixel(pixel(retained, 0, 0), (51, 230, 102, 255))
            # Construct a complete graph through MCP, rather than loading a prepared
            # graph. Every channel in one Image draw observes the same frame.
            call("open_project", {"path": path, "discard_unsaved": True})
            for name in ("bufferA", "bufferB", "bufferC", "bufferD", "cubeA"):
                call("control_passes", {"action": "add", "pass": name})
            def bind(pass_name, channel, source, sampler=None):
                arguments = {"pass": pass_name, "channel": channel, "action": "set", "source": source}
                if sampler is not None:
                    arguments["sampler"] = sampler
                return call("control_channel", arguments)["structuredContent"]
            nearest = {"filter": "nearest", "anisotropy": 1}
            buffer = lambda letter: {"type": "buffer", "buffer": letter}
            bind("bufferA", 0, buffer("A"), nearest)
            bind("bufferA", 1, buffer("D"), nearest)
            for consumer, producer in (("bufferB", "A"), ("bufferC", "B"), ("bufferD", "C")):
                bind(consumer, 0, buffer(producer), nearest)
            bind("cubeA", 0, {"type": "cubeA"}, nearest)
            for i, letter in enumerate("ABCD"):
                bind("image", i, buffer(letter), nearest)
            call("set_shader_code", {"pass": "bufferA", "code": """\
void mainImage(out vec4 c, in vec2 p) {
    float self=texture(iChannel0,vec2(.5)).r, later=texture(iChannel1,vec2(.5)).r;
    c=vec4(fract(self+later+.03125),self,later,1);
}"""})
            for name in ("bufferB", "bufferC", "bufferD"):
                call("set_shader_code", {"pass": name, "code": """\
void mainImage(out vec4 c, in vec2 p) { c=vec4(fract(texture(iChannel0,vec2(.5)).r+.0625),0,0,1); }
"""})
            call("set_shader_code", {"pass": "image", "code": """\
void mainImage(out vec4 c, in vec2 p) {
    vec3 history=texture(iChannel0,vec2(.5)).rgb;
    float a=history.r, b=texture(iChannel1,vec2(.5)).r;
    float d=texture(iChannel2,vec2(.5)).r, e=texture(iChannel3,vec2(.5)).r;
    if(p.x < iResolution.x/2.0)
        c=vec4(fract(b-a+1.0),fract(d-b+1.0),fract(e-d+1.0),1);
    else
        c=vec4(abs(a-fract(history.g+history.b+.03125)),
               abs(fract(history.b-history.g+1.0)-.1875),0,1);
}"""})
            assert call("compile")["structuredContent"]["success"]
            deadline = time.monotonic() + 15
            while True:
                w, _, ordered = wait_for_capture("image")
                actual = pixel(ordered, 0, 0)
                history = pixel(ordered, w-1, 0)
                if (all(abs(a-b) <= 1 for a, b in zip(actual, (16, 16, 16, 255))) and
                        all(abs(a-b) <= 1 for a, b in zip(history, (0, 0, 0, 255)))):
                    break
                assert time.monotonic() < deadline, (actual, history)
                time.sleep(.05)

            cube_graph = """\
void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d) {
    vec3 q=abs(d); float face;
    if(q.x>q.y && q.x>q.z) face=d.x>0.0?1.0:2.0;
    else if(q.y>q.z) face=d.y>0.0?3.0:4.0;
    else face=d.z>0.0?5.0:6.0;
    vec4 previous=texture(iChannel0,-d);
    c=vec4(face/8.0,fract(previous.g+.0625),previous.r,1);
}"""
            call("set_shader_code", {"pass": "cubeA", "code": cube_graph})
            bind("image", 0, {"type": "cubeA"}, nearest)
            call("set_shader_code", {"pass": "image", "code": """\
void mainImage(out vec4 c,in vec2 p) {
    int face=min(int(p.x*6.0/iResolution.x),5);
    vec3 d=face==0?vec3(1,0,0):face==1?vec3(-1,0,0):face==2?vec3(0,1,0):
           face==3?vec3(0,-1,0):face==4?vec3(0,0,1):vec3(0,0,-1);
    c=texture(iChannel0,d);
}"""})
            assert call("compile")["structuredContent"]["success"]
            deadline = time.monotonic() + 15
            expected_faces = (32, 64, 96, 128, 159, 191)
            expected_opposites = (64, 32, 128, 96, 191, 159)
            while True:
                w, h, faces = wait_for_capture("image")
                samples = [pixel(faces, min(w-1, int((i+.5)*w/6)), 0) for i in range(6)]
                if all(abs(sample[0]-expected_faces[i]) <= 1 and
                       abs(sample[2]-expected_opposites[i]) <= 1 for i, sample in enumerate(samples)):
                    break
                assert time.monotonic() < deadline, samples
                time.sleep(.05)
            observed = {samples[0][1]}
            deadline = time.monotonic() + 5
            while len(observed) < 2 and time.monotonic() < deadline:
                _, _, frame = wait_for_capture("image")
                observed.add(pixel(frame, min(w-1, w//12), 0)[1])
            assert len(observed) >= 2, "Cube A feedback did not advance"
            # Establish a distinct old value before removing and re-adding the cube.
            call("set_shader_code", {"pass": "cubeA", "code":
                "void mainCubemap(out vec4 c,in vec2 p,in vec3 o,in vec3 d){c=vec4(0,.75,0,1);}"})
            assert call("compile")["structuredContent"]["success"]
            deadline = time.monotonic() + 15
            while True:
                w, _, frame = wait_for_capture("image")
                old = pixel(frame, min(w-1, w//12), 0)
                if abs(old[0]) <= 1 and abs(old[1]-191) <= 1 and abs(old[2]) <= 1:
                    break
                assert time.monotonic() < deadline, old
                time.sleep(.05)
            call("control_passes", {"action": "remove", "pass": "cubeA"})
            assert call("control_channel", {"pass": "image", "channel": 0})["structuredContent"]["source"] == {"type": "none"}
            call("control_passes", {"action": "add", "pass": "cubeA"})
            bind("cubeA", 0, {"type": "cubeA"}, nearest)
            bind("image", 0, {"type": "cubeA"}, nearest)
            assert call("compile")["structuredContent"]["success"]
            deadline = time.monotonic() + 15
            while True:
                w, _, frame = wait_for_capture("image")
                fresh = pixel(frame, min(w-1, w//12), 0)
                # The bundled +X direction template renders approximately (1,.5,.5).
                if abs(fresh[0]-255) <= 1 and abs(fresh[1]-127) <= 1 and abs(fresh[2]-127) <= 1:
                    break
                assert time.monotonic() < deadline, fresh
                time.sleep(.05)
            call("set_shader_code", {"pass": "cubeA", "code": cube_graph})
            assert call("compile")["structuredContent"]["success"]
            authored = call("get_project")["structuredContent"]
            assert authored["dirty"] and authored["project"]["version"] == 2
            multipass_copy = Path(directory) / "multipass-copy.json"
            call("save_project", {"path": str(multipass_copy)})
            stored = json.loads(multipass_copy.read_text())
            assert stored["version"] == 3 and stored["passes"]["cubeA"]["channels"][0]["type"] == "cubeA"
            call("open_project", {"path": str(multipass_copy)})
            assert call("get_project")["structuredContent"]["project"]["passes"]["cubeA"]["source"] == cube_graph
            assert call("compile")["structuredContent"]["success"]
            # A tracks its previous published value and the current iFrame independently.
            # Both channels encode the same modulo-256 counter only if feedback is current.
            feedback = """void mainImage(out vec4 c, in vec2 p) {
                float previous = texelFetch(iChannel0, ivec2(0), 0).r;
                c = vec4(mod(previous * 256.0 + 1.0, 256.0) / 256.0,
                         mod(float(iFrame) + 1.0, 256.0) / 256.0, 0.0, 1.0);
            }"""
            (capture_root / "feedback.glsl").write_text(feedback)
            feedback_path = capture_root / "feedback.json"
            feedback_path.write_text(json.dumps({"format": "fragmentoy", "version": 3,
                "metadata": {"title": "Feedback capture"}, "passes": {
                    "image": capture_passes["image"],
                    "bufferA": {"sourceFile": "feedback.glsl", "channels": [
                        {"type": "buffer", "buffer": "A"}, None, None, None]}}}))
            call("open_project", {"path": str(feedback_path), "discard_unsaved": True})
            # Wait for the opened project's shader to be published before inspecting its feedback.
            assert call("compile")["structuredContent"]["success"]
            _, _, first_feedback = wait_for_capture("bufferA")
            first_counter = pixel(first_feedback, 0, 0)
            assert abs(first_counter[0] - first_counter[1]) <= 1, first_counter
            observed = {first_counter[0]}
            deadline = time.monotonic() + 5
            while len(observed) < 2 and time.monotonic() < deadline:
                _, _, feedback_rows = decode_png(call("get_buffer_image", {"buffer": "bufferA"})["content"])
                counter = pixel(feedback_rows, 0, 0)
                assert abs(counter[0] - counter[1]) <= 1, counter
                observed.add(counter[0])
            assert len(observed) >= 2, "Feedback did not advance across completed captures"

            # Cube A project exercises the actual MCP editing and last-valid preview path.
            cube_root = Path(directory) / "cube"
            cube_root.mkdir()
            cube_image = "void mainImage(out vec4 c, in vec2 p) { c=texture(iChannel0, vec3(1,0,0)); }"
            cube_code = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { c=vec4(0.2,0.4,0.6,1); }"
            cube_changed = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { c=vec4(0.8,0.4,0.2,1); }"
            cube_bad = "void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) { invalid; }"
            (cube_root / "image.glsl").write_text(cube_image)
            (cube_root / "cube-a.glsl").write_text(cube_code)
            (cube_root / "common.glsl").write_text("float value = 1.0;\n")
            cube_path = cube_root / "project.json"
            cube_path.write_text(json.dumps({"format": "fragmentoy", "version": 3, "passes": {
                "image": {"sourceFile": "image.glsl", "channels": [{"type": "cubeA"}, None, None, None]},
                "common": {"sourceFile": "common.glsl"},
                "cubeA": {"sourceFile": "cube-a.glsl", "channels": [{"type": "cubeA"}, None, None, None]}}}))
            call("open_project", {"path": str(cube_path), "discard_unsaved": True})
            state = call("get_project")["structuredContent"]
            assert not state["dirty"] and state["project"]["version"] == 2
            assert state["project"]["passes"]["cubeA"]["source"] == cube_code
            assert state["project"]["passes"]["cubeA"]["sourceFile"] == "cube-a.glsl"
            assert len(state["project"]["passes"]["cubeA"]["channels"]) == 4
            assert state["project"]["passes"]["cubeA"]["channels"][0]["type"] == "cubeA"
            assert state["project"]["passes"]["image"]["channels"][0]["type"] == "cubeA"
            assert call("compile")["structuredContent"]["success"]

            def wait_for_color(expected):
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    _, _, captured = wait_for_capture("image")
                    actual = pixel(captured, 0, 0)
                    if all(abs(a - b) <= 1 for a, b in zip(actual, expected)):
                        return
                    time.sleep(0.05)
                raise AssertionError(("Cube A image did not reach expected color", actual, expected))

            wait_for_color((51, 102, 153, 255))
            call("set_shader_code", {"pass": "cubeA", "code": cube_changed})
            state = call("get_project")["structuredContent"]
            assert state["dirty"] and state["project"]["passes"]["cubeA"]["source"] == cube_changed
            assert call("compile")["structuredContent"]["success"]
            wait_for_color((204, 102, 51, 255))
            call("set_shader_code", {"pass": "cubeA", "code": cube_bad})
            result = call("compile")["structuredContent"]
            assert not result["success"] and any(d["source"] == "cubeA" for d in result["diagnostics"])
            assert call("get_project")["structuredContent"]["project"]["passes"]["cubeA"]["source"] == cube_bad
            wait_for_color((204, 102, 51, 255))
            call("set_shader_code", {"pass": "common", "code": "invalid common syntax;"})
            result = call("compile")["structuredContent"]
            assert not result["success"] and any(d["source"] == "common" for d in result["diagnostics"])
            call("set_shader_code", {"pass": "common", "code": "float value = 1.0;\n"})
            call("set_shader_code", {"pass": "cubeA", "code": cube_changed})
            cube_copy = cube_root / "copy.json"
            call("save_project", {"path": str(cube_copy)})
            saved_cube = json.loads(cube_copy.read_text())
            assert saved_cube["version"] == 3 and saved_cube["passes"]["cubeA"]["channels"][0]["type"] == "cubeA"
            assert (cube_root / saved_cube["passes"]["cubeA"]["sourceFile"]).read_text() == cube_changed
            assert (cube_root / "cube-a.glsl").read_text() == cube_code
            call("open_project", {"path": str(cube_copy)})
            assert call("get_project")["structuredContent"]["project"]["passes"]["cubeA"]["source"] == cube_changed
            call("reload_project")
            assert call("compile")["structuredContent"]["success"]
            unsupported = call("get_buffer_image", {"buffer": "cubeA"}, error=True)
            assert "Cube A" in str(unsupported["content"])
            # New project has no buffer passes; previous-project targets must not leak.
            call("open_project", {"path": path, "discard_unsaved": True})
            call("set_shader_code", {"pass": "cubeA", "code": cube_code}, error=True)
            assert "cubeA" not in call("get_project")["structuredContent"]["project"]["passes"]
            call("get_buffer_image", {"buffer": "bufferD"}, error=True)
        print("MCP HTTP smoke passed: authentication, project workflows and render-target PNG capture")
    finally:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            raise RuntimeError("Fragmentoy did not terminate")
        finally:
            config.cleanup()


if __name__ == "__main__":
    main()
