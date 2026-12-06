"""Run the whole local research workflow while every non-loopback network access is refused.

    python tools/offline_check.py --work DIR [--with-training]

A Python audit hook (installed in this process and, via an injected ``sitecustomize``, in every child
Python process such as ``ufc-server`` and evaluation workers) raises on any ``socket.connect``,
``socket.sendto`` or ``socket.getaddrinfo`` that targets something other than 127.0.0.0/8, ::1 or
localhost, and records the attempt. The check passes when every step succeeds and nothing was refused.
Scope: Python-level network access of these processes. Native code here only opens the loopback server.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import textwrap
import time
import urllib.request

HOOK = textwrap.dedent('''
    import os, sys
    _LOG = os.environ.get("UFC_OFFLINE_LOG")
    def _loopback(host):
        if host is None: return True
        host = host.decode() if isinstance(host, bytes) else str(host)
        return host in ("localhost", "::1", "") or host.startswith("127.")
    def _hook(event, args):
        if event in ("socket.connect", "socket.sendto"):
            address = args[1]
            host = address[0] if isinstance(address, tuple) else None
            if isinstance(address, tuple) and not _loopback(host): _refuse(event, host)
        elif event == "socket.getaddrinfo":
            if not _loopback(args[0]): _refuse(event, args[0])
    def _refuse(event, host):
        if _LOG:
            with open(_LOG, "a", encoding="utf-8") as f: f.write(f"{os.getpid()} {event} {host}\\n")
        raise ConnectionRefusedError(f"offline check: {event} to {host!r} refused")
    sys.addaudithook(_hook)
''')


def main(argv=None) -> int:
    p = argparse.ArgumentParser(); p.add_argument("--work", required=True)
    p.add_argument("--with-training", action="store_true", help="also train/load a tiny SB3 policy (needs torch+SB3)")
    a = p.parse_args(argv)
    work = Path(a.work).resolve(); work.mkdir(parents=True, exist_ok=True)
    hook_dir = work / "offline_hook"; hook_dir.mkdir(exist_ok=True)
    (hook_dir / "sitecustomize.py").write_text(HOOK, encoding="utf-8")
    log = work / "refused.log"; log.write_text("", encoding="utf-8")
    os.environ["UFC_OFFLINE_LOG"] = str(log)
    os.environ["PYTHONIOENCODING"] = "utf-8"                         # child output is decoded as UTF-8 below
    os.environ["PYTHONPATH"] = str(hook_dir) + os.pathsep + os.environ.get("PYTHONPATH", "")
    exec(HOOK, {"__name__": "offline_hook"})                        # this process too

    repo = Path(__file__).resolve().parents[1]
    steps = {}

    def step(name, fn):
        start = time.perf_counter()
        try:
            detail = fn(); steps[name] = {"ok": True, "seconds": round(time.perf_counter() - start, 2), "detail": detail}
        except Exception as exc:
            steps[name] = {"ok": False, "error": f"{type(exc).__name__}: {exc}"}

    # 0) the hook really blocks (sanity: an outside connection must be refused)
    def blocked():
        import socket
        try:
            socket.create_connection(("example.org", 80), timeout=3)
        except ConnectionRefusedError as exc:
            return str(exc)
        raise AssertionError("an outside connection was not refused")
    step("hook refuses outside connections", blocked)
    sanity_lines = log.read_text(encoding="utf-8").splitlines()

    server = subprocess.Popen([sys.executable, "-m", "ufc_env.server", "--port", "0", "--trace-dir", str(work / "traces")],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8")
    port = int(server.stdout.readline().split("127.0.0.1:")[1].split()[0])
    from ufc_env.client import SimulationClient, play_live_match
    from ufc_env.agents import ScriptedAgent

    def live():
        with SimulationClient(port=port) as c:
            m = c.create_match(0, 1, controllers=("external", "native:Normal"), record=True)
            s = play_live_match(m, {"fighter_0": ScriptedAgent()}, seed=3)
            trace = m.last_transition.info["trace"]; m.close()
        from ufc_env import _core
        v = _core.replay_and_verify(str(work / "traces" / trace))
        assert v["verified"]
        return {"steps": s["steps"], "category": s["category"], "trace_verified": True}
    step("local server + Python agent live match + recording", live)
    server.terminate(); server.wait(timeout=20); server.stdout.close(); server.stderr.close()

    config = work / "eval.toml"
    config.write_text('seeds = [20000, 20001]\nmax_steps = 2000\nrecord_traces = "all"\n[agents.a]\nclass = "ufc_env.agents:ScriptedAgent"\n'
                      '[agents.b]\nclass = "ufc_env.agents:NativeAIAgent"\nkwargs = { difficulty = "Easy" }\n'
                      '[[matchups]]\nagent_a = "a"\nagent_b = "b"\nfighters_a = [0, 2]\nfighters_b = [1]\n', encoding="utf-8")

    def evaluate():
        r = subprocess.run([sys.executable, "-m", "ufc_env.evaluation", "run", str(config), "--out", str(work / "run"),
                            "--workers", "2"], capture_output=True, text=True, encoding="utf-8", timeout=1200)
        assert r.returncode == 0, r.stderr
        return json.loads(r.stdout)
    step("headless parallel evaluation (2 workers)", evaluate)

    if a.with_training:
        def train():
            r = subprocess.run([sys.executable, str(repo / "examples" / "train_ppo.py"), "--timesteps", "128", "--rollout-steps", "64",
                                "--max-steps", "64", "--eval-seeds", "20001", "--out", str(work / "ppo"), "--device", "cpu"],
                               capture_output=True, text=True, encoding="utf-8", timeout=1200)
            assert r.returncode == 0, r.stderr
            from ufc_env.agents import SB3PolicyAgent
            agent = SB3PolicyAgent(str(work / "ppo" / "model.zip"), device="cpu")   # load the local model again
            return {"training": json.loads(r.stdout.splitlines()[-1]), "reloaded_on": agent.device}
        step("train, save and load a local SB3 policy (CPU)", train)

    def registry():
        from ufc_env.registry import ModelRegistry
        reg = ModelRegistry(work / "models.json")
        reg.register("offline-scripted", "ufc_env.agents:ScriptedAgent", version="1")
        return reg.validate("offline-scripted")
    step("model registry", registry)

    def dashboard():
        from ufc_env.dashboard import build_report, serve
        import threading
        build_report([work], work / "report.html")
        httpd = serve([work], port=0); t = threading.Thread(target=httpd.serve_forever, daemon=True); t.start()
        try:
            body = urllib.request.urlopen(f"http://127.0.0.1:{httpd.server_address[1]}/", timeout=20).read()
        finally:
            httpd.shutdown(); httpd.server_close()
        page = (work / "report.html").read_text(encoding="utf-8")
        assert "<script" not in page and "https://" not in page
        return {"report_bytes": len(page), "served_bytes": len(body)}
    step("dashboard (HTML file and 127.0.0.1 server)", dashboard)

    def export():
        from ufc_env.export import export_run
        r = export_run(work / "run", work / "share")
        assert r["ok"]
        return {"exported": r["exported_files"], "traces": r["traces_verified"]}
    step("export a sharing copy", export)

    refused = [l for l in log.read_text(encoding="utf-8").splitlines() if l not in sanity_lines]
    report = {"steps": steps, "refused_network_attempts_during_workflow": refused,
              "all_passed": all(s["ok"] for s in steps.values()) and not refused}
    print(json.dumps(report, indent=1))
    return 0 if report["all_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
