"""``ufc-server``: the headless local simulation server (protocol 1, loopback only).

Runs entirely on this computer: no account, network service or GPU is involved. Stop it with
Ctrl+C; recorded sessions that are still open are saved to the trace directory on shutdown.
"""
from __future__ import annotations

import argparse
import threading
import sys

from . import _core
from .client import DEFAULT_PORT


def make_options(trace_dir: str | None = None, *, max_sessions: int = 16, max_connections: int = 16,
                 reattach_timeout: float = 120.0, action_timeout: float = 0.0,
                 assets_dir: str | None = None) -> _core.LiveOptions:
    from .visual import find_assets
    options = _core.LiveOptions()
    options.trace_dir = trace_dir or ""
    options.assets_dir = find_assets(assets_dir) or ""
    options.max_sessions = max_sessions
    options.max_connections = max_connections
    options.reattach_timeout = reattach_timeout
    options.action_timeout = action_timeout
    return options


class LocalServer:
    """Run a server in a background thread (tests, notebooks). ``port=0`` picks a free port.

    The native poll loop releases the GIL while it waits, so clients in the same process work.
    """

    def __init__(self, host: str = "127.0.0.1", port: int = 0, **options):
        self.server = _core.LiveServer(host, port, make_options(**options))
        self.host, self.port = self.server.host, self.server.port
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, name="ufc-live-server", daemon=True)
        self._thread.start()

    def _run(self) -> None:
        while not self._stop.is_set():
            self.server.poll(50)

    def close(self) -> None:
        self._stop.set()
        self._thread.join(timeout=10)
        self.server.close()

    def __enter__(self): return self
    def __exit__(self, *exc): self.close()


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(prog="ufc-server", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", default="127.0.0.1", help="loopback address to bind (127.x.x.x or localhost)")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"TCP port (default {DEFAULT_PORT}; 0 = any free port)")
    parser.add_argument("--trace-dir", default=None, help="enable recording; traces are written here")
    parser.add_argument("--max-sessions", type=int, default=16)
    parser.add_argument("--max-connections", type=int, default=16)
    parser.add_argument("--reattach-timeout", type=float, default=120.0,
                        help="seconds a session waits for a disconnected controller before it fails")
    parser.add_argument("--action-timeout", type=float, default=0.0,
                        help="if > 0, a step whose actions are incomplete for this long fails the session")
    parser.add_argument("--assets", default=None,
                        help="game assets/ directory for rendered frames (default: UFC_ASSETS_DIR or a checkout)")
    args = parser.parse_args(argv)
    try:
        server = _core.LiveServer(args.host, args.port, make_options(
            args.trace_dir, max_sessions=args.max_sessions, max_connections=args.max_connections,
            reattach_timeout=args.reattach_timeout, action_timeout=args.action_timeout, assets_dir=args.assets))
    except (ValueError, RuntimeError) as exc:
        print(f"ufc-server: {exc}", file=sys.stderr)
        return 2
    print(f"ufc-server: listening on {server.host}:{server.port} (protocol {_core.LIVE_PROTOCOL_VERSION}, "
          f"engine {_core.ENGINE_VERSION}); recording {'to ' + args.trace_dir if args.trace_dir else 'disabled'}; "
          "Ctrl+C to stop", flush=True)
    try:
        while True:
            server.poll(200)
    except KeyboardInterrupt:
        pass
    finally:
        server.close()
        print("ufc-server: stopped", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
