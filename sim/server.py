"""Serve the offline Three.js UI and a loopback-only WebSocket estimator bridge."""
import argparse
import asyncio
import json
import sys
import threading
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "python_deps"))
sys.path.insert(0, str(ROOT.parent))

from sim.bridge import Session, defaults


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT), **kwargs)

    def do_GET(self):
        if self.path == "/api/config":
            data = json.dumps(defaults()).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)
        else:
            super().do_GET()

    def log_message(self, *args):
        pass


async def bridge(socket):
    session = Session()
    await socket.send(json.dumps(dict(type="hello", config=defaults())))
    async for raw in socket:
        try:
            message = json.loads(raw)
            if message["type"] == "configure":
                result = session.configure(message["values"])
            elif message["type"] == "reset":
                session.estimator.reset()
                result = dict(type="reset")
            elif message["type"] == "frame":
                result = session.process(message)
            else:
                raise ValueError("unknown message type")
        except (ValueError, TypeError, KeyError) as error:
            result = dict(type="error", message=str(error))
        await socket.send(json.dumps(result, allow_nan=False))


async def run_bridge(port: int, http_port: int):
    from websockets.asyncio.server import serve
    async with serve(bridge, "127.0.0.1", port, max_size=65536,
                     origins=[None, f"http://127.0.0.1:{http_port}", f"http://localhost:{http_port}"]):
        await asyncio.Future()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--ws-port", type=int, default=8765)
    parser.add_argument("--http-only", action="store_true")
    args = parser.parse_args()
    # Snapshot allows the same defaults to bootstrap under a plain static server.
    (ROOT / "defaults.json").write_text(json.dumps(defaults(), indent=2), encoding="utf-8")
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"Simulator http://127.0.0.1:{args.port}", flush=True)
    try:
        if args.http_only:
            server.serve_forever()
        else:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            print(f"Estimator ws://127.0.0.1:{args.ws_port}", flush=True)
            asyncio.run(run_bridge(args.ws_port, args.port))
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
