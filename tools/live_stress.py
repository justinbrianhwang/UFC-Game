"""Load and abuse test of the live server as a separate process (``ufc-server``).

    python tools/live_stress.py --work DIR [--sessions 16] [--flood-lines 20000] [--connections 60] [--ruleset advanced]

1. Starts ``ufc-server --trace-dir DIR/traces`` on a free port and samples its resident memory.
2. Creates the maximum number of sessions (all recording); one more ``create`` must fail with ``limit``.
3. Plays every session to its natural end in parallel threads (scripted agent vs native Hard), while one
   connection sends malformed requests and another thread opens connections beyond the limit. With
   ``--ruleset advanced`` the sessions use the advanced rules, are created with ``render=True`` and fetch
   an 84x84 frame every 200 steps; the flood also sends frame requests with an oversized image, and a
   separate connection sends a request larger than the message limit (refused, connection closed).
4. Closes everything, verifies every trace with ``replay_and_verify`` and checks that no token appears in
   the server's output or in any trace file.
Prints a JSON report; exit code 0 when every check passes. Needs ``psutil`` for the memory figures.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import socket
import subprocess
import sys
import threading
import time


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--work", required=True)
    p.add_argument("--sessions", type=int, default=16)
    p.add_argument("--flood-lines", type=int, default=20000)
    p.add_argument("--connections", type=int, default=60)
    p.add_argument("--ruleset", choices=("legacy", "advanced"), default="legacy")
    a = p.parse_args(argv)
    advanced = a.ruleset == "advanced"
    from ufc_env import _core
    from ufc_env.agents import ScriptedAgent
    from ufc_env.client import ProtocolError, SimulationClient
    try:
        import psutil
    except ImportError:
        psutil = None
    work = Path(a.work); traces = work / "traces"; work.mkdir(parents=True, exist_ok=True)
    if any(traces.glob("*.ufctrace")): raise SystemExit("use a fresh --work directory")
    proc = subprocess.Popen([sys.executable, "-m", "ufc_env.server", "--port", "0", "--trace-dir", str(traces),
                             "--max-sessions", str(a.sessions), "--max-connections", "32"],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    first = proc.stdout.readline()
    port = int(first.split("127.0.0.1:")[1].split()[0])
    samples, stop = [], threading.Event()
    def sample():
        if psutil is None: return
        root = psutil.Process(proc.pid)          # on Windows a venv's python.exe is a launcher; the server
        while not stop.is_set():                 # then runs as its child, so the whole tree is summed
            try:
                tree = [root] + root.children(recursive=True)
                samples.append((time.perf_counter(), sum(p.memory_info().rss for p in tree), len(tree)))
            except psutil.Error: break
            time.sleep(0.25)
    sampler = threading.Thread(target=sample); sampler.start()
    time.sleep(0.5)
    failures, tokens, report = [], [], {}
    clients = [SimulationClient(port=port, timeout=60) for _ in range(a.sessions)]
    matches = []
    for i, c in enumerate(clients):
        extra_args = {"ruleset": "advanced", "render": True} if advanced else {}
        m = c.create_match(i % 8, (i + 3) % 8, controllers=("external", "native:Hard"), record=True,
                           names=(f"stress-{i}", "native Hard"), **extra_args)
        tokens += [m.owner_token] + [t for t in m.side_tokens if t]
        matches.append(m)
    extra = SimulationClient(port=port, timeout=20)
    try:
        extra.create_match(); failures.append("session limit not enforced")
    except ProtocolError as e:
        report["create_beyond_limit"] = e.code
        if e.code != "limit": failures.append(f"unexpected error beyond the limit: {e.code}")
    results = [None] * a.sessions
    def play(i):
        m = matches[i]; agent = ScriptedAgent()
        obs = m.reset(1000 + i); agent.reset(m.seeds["policies"][0], {})
        frames = 0
        while not m.done:
            obs = m.step({"fighter_0": agent.act(obs["fighter_0"])}).observations
            if advanced and m.step_index % 200 == 0:
                if m.frame(84, 84).shape == (84, 84, 3): frames += 1
        results[i] = {"category": m.category, "steps": m.step_index, "trace": m.close(), "frames": frames}
    flood = {"answered": 0, "errors": {}}
    def flood_requests():
        s = socket.create_connection(("127.0.0.1", port), timeout=30); f = s.makefile("rwb")
        f.write(b'{"id":0,"op":"hello","protocol":1}\n'); f.flush(); f.readline()
        bad = [b'{"id":1,"op":\n', b'[]\n', b'{"id":2,"op":"x"}\n', b'{"id":3,"op":"attach","session":"s1","token":"' + b"0" * 32 + b'"}\n',
               b'{"id":4,"op":"step","session":"s2","step":-1,"actions":{"0":{}}}\n', b"{" * 30 + b"\n"]
        if advanced:
            bad += [b'{"id":5,"op":"frame","session":"s1","width":4096,"height":4096}\n']
        for k in range(a.flood_lines):
            f.write(bad[k % len(bad)]); f.flush()
            r = json.loads(f.readline()); flood["answered"] += 1
            code = r["error"]["code"]; flood["errors"][code] = flood["errors"].get(code, 0) + 1
        s.close()
    conn_flood = {"accepted": 0, "refused": 0}
    def flood_connections():
        socks = []
        for _ in range(a.connections):
            try: socks.append(socket.create_connection(("127.0.0.1", port), timeout=10))
            except OSError: conn_flood["refused"] += 1
        for s in socks:
            try:
                s.sendall(b'{"id":1,"op":"hello","protocol":1}\n'); line = s.makefile("rb").readline()
                ok = bool(line) and json.loads(line).get("ok")
            except OSError: ok = False
            conn_flood["accepted" if ok else "refused"] += 1
        time.sleep(1.0)
        for s in socks: s.close()
    def oversized():
        # a request larger than the message limit: answered with message_too_large, then the connection closes
        s = socket.create_connection(("127.0.0.1", port), timeout=30); f = s.makefile("rwb")
        f.write(b'{"id":0,"op":"hello","protocol":2}\n'); f.flush(); f.readline()
        f.write(b'{"id":1,"op":"ping","pad":"' + b"x" * (_core.LIVE_MAX_MESSAGE_BYTES + 10) + b'"}\n'); f.flush()
        r = json.loads(f.readline())
        try: closed = f.readline() == b""
        except OSError: closed = True
        report["oversized_request"] = {"code": r["error"]["code"], "connection_closed": closed}
        if r["error"]["code"] != "message_too_large" or not closed: failures.append("oversized request not refused")
        s.close()
    started = time.perf_counter()
    threads = [threading.Thread(target=play, args=(i,)) for i in range(a.sessions)]
    threads += [threading.Thread(target=flood_requests), threading.Thread(target=flood_connections)]
    for t in threads: t.start()
    for t in threads: t.join(600)
    wall = time.perf_counter() - started
    if advanced: oversized()
    for c in clients: c.close()
    extra.close()
    time.sleep(0.5)
    proc.terminate(); out, err = proc.communicate(timeout=30)
    stop.set(); sampler.join()
    if any(r is None for r in results): failures.append("a session did not finish")
    verified = []
    for r in results:
        if not r or not r["trace"]: failures.append("a session saved no trace"); continue
        v = _core.replay_and_verify(str(traces / r["trace"]))
        verified.append(bool(v["verified"]) and v["steps"] == r["steps"])
    if not all(verified): failures.append("a trace did not verify")
    blobs = [first + out + err] + [t.read_text(encoding="utf-8") for t in traces.glob("*.ufctrace")]
    if any(tok in b for tok in tokens for b in blobs): failures.append("a token appeared in server output or a trace")
    if flood["answered"] != a.flood_lines: failures.append("not every malformed request was answered")
    rss = [s[1] for s in samples]
    report.update({
        "sessions": a.sessions, "wall_seconds": round(wall, 1),
        "ruleset": a.ruleset, "frames_fetched": sum(r.get("frames", 0) for r in results if r),
        "total_steps": sum(r["steps"] for r in results if r), "categories": sorted({r["category"] for r in results if r}),
        "traces_verified": f"{sum(verified)}/{a.sessions}", "malformed_requests": flood,
        "connection_flood": conn_flood, "tokens_checked": len(tokens),
        "server_rss_mb": None if not rss else {"start": round(rss[0] / 2**20, 1), "peak": round(max(rss) / 2**20, 1),
                                              "end": round(rss[-1] / 2**20, 1), "samples": len(rss),
                                              "processes": max(s[2] for s in samples)},
        "failures": failures, "passed": not failures})
    print(json.dumps(report, indent=1))
    (work / "live_stress.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
