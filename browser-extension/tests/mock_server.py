#!/usr/bin/env python3
"""Loopback-only test peer for Firefox development, not the native Browser Bridge."""
import argparse
import asyncio
import json
from pathlib import Path

from websockets.asyncio.server import serve
from websockets.exceptions import ConnectionClosed


DEMO_PROJECT = {
    "ver": "0.1",
    "info": {"name": "Fragmentoy Bridge Test", "description": "Local test project", "tags": []},
    "renderpass": [{
        "type": "image", "name": "Image", "description": "",
        "code": "void mainImage(out vec4 fragColor, in vec2 fragCoord) {\n    fragColor = vec4(fragCoord / iResolution.xy, 0.5, 1.0);\n}",
        "inputs": [], "outputs": [{"id": 37, "channel": 0}],
    }],
}


async def main(args):
    project = json.loads(args.fixture.read_text(encoding="utf-8")) if args.fixture else DEMO_PROJECT

    async def handle(socket):
        nonlocal project
        try:
            async for message in socket:
                request = json.loads(message)
                reply = {"version": 1, "id": request.get("id"), "status": "success"}
                method = request.get("method")
                if request.get("version") != 1:
                    reply.update(status="error", message="Unsupported protocol version")
                elif method == "export_project":
                    project = request["project"]
                    print(f"Export received: {project.get('info', {}).get('name', 'Untitled')} ({len(project['renderpass'])} passes)", flush=True)
                    if args.output:
                        args.output.write_text(json.dumps(project, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
                elif method == "import_project":
                    reply["project"] = project
                    print("Import requested: sending project", flush=True)
                else:
                    reply.update(status="error", message="Unknown method")
                await socket.send(json.dumps(reply))
        except ConnectionClosed:
            pass
        except (KeyError, TypeError, ValueError):
            print("Invalid test request", flush=True)

    # Accept connections only on loopback; this mock intentionally has no
    # production authentication. Do not run it as a real application service.
    async with serve(handle, "127.0.0.1", 18765) as server:
        print("READY ws://127.0.0.1:18765", flush=True)
        await server.serve_forever()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture", type=Path, help="Initial Shadertoy JSON project (optional)")
    parser.add_argument("--output", type=Path, help="Write the last received test export to JSON (optional)")
    try:
        asyncio.run(main(parser.parse_args()))
    except KeyboardInterrupt:
        pass
