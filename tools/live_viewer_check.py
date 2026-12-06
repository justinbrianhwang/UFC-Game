"""Real-process check of the game's live mode: a Python policy controls side 0 of a match hosted and
drawn by the game (``--live``), against the server-side native AI on side 1.

    python tools/live_viewer_check.py --game PATH/TO/UFC_Championship --work DIR [--port 8799] [--screenshots]

Checks (JSON report, exit code 0 if all pass):
  * the client connects to the game's server and plays a full recorded match;
  * a deliberate 1.5 s policy delay does not advance the step counter or the fight clock;
  * the hashes equal the same match played against the headless server (rendering never changes it);
  * the recorded trace replays and verifies;
  * closing the session with --live-exit ends the game with exit code 0;
  * closing the viewer window mid-match (normal close request) disconnects the client without
    corrupting anything: the partial trace saved on shutdown verifies and matches the hashes the
    client received.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import platform
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from window_close import request_close  # noqa: E402

from ufc_env import _core  # noqa: E402
from ufc_env.agents import ScriptedAgent  # noqa: E402
from ufc_env.client import SimulationClient  # noqa: E402
from ufc_env.server import LocalServer  # noqa: E402


def connect(port: int, timeout: float = 60.0, name: str = "live_viewer_check") -> SimulationClient:
    deadline = time.monotonic() + timeout
    while True:
        try:
            return SimulationClient(port=port, timeout=30, name=name)
        except OSError:
            if time.monotonic() > deadline: raise
            time.sleep(0.25)


def grab(path: Path) -> str | None:
    try:
        from PIL import ImageGrab
        ImageGrab.grab().save(path)
        return path.name
    except Exception as exc:  # screenshots are optional evidence
        return f"unavailable: {type(exc).__name__}"


def play(client, seed, *, record, stop_after=None, delay_at=None, observer=None, pace=0.0, shots=None):
    match = client.create_match(0, 5, controllers=("external", "native:Hard"), record=record,
                                names=("ScriptedAgent (Python)", "native Hard"))
    agent = ScriptedAgent()
    obs = match.reset(seed); agent.reset(match.seeds["policies"][0], {})
    hashes, wait = [], None
    while not match.done:
        if delay_at is not None and match.step_index == delay_at:
            before = observer.request("observe", session=match.id)
            time.sleep(1.5)                                   # the policy "thinks" for 1.5 s
            if shots: shots["waiting"] = grab(shots["dir"] / "live_waiting_for_policy.png")
            after = observer.request("observe", session=match.id)
            wait = {"step_before": before["step"], "step_after": after["step"],
                    "fight_seconds_before": before["observation"]["fightSeconds"],
                    "fight_seconds_after": after["observation"]["fightSeconds"],
                    "round_time_left_before": before["observation"]["roundTimeLeft"],
                    "round_time_left_after": after["observation"]["roundTimeLeft"],
                    "waiting_seconds_reported": after.get("waiting_seconds")}
        if shots and match.step_index == 900: shots["ongoing"] = grab(shots["dir"] / "live_ongoing_match.png")
        t = match.step({"fighter_0": agent.act(obs["fighter_0"])})
        obs = t.observations; hashes.append(t.info["hash"])
        if pace: time.sleep(pace)
        if stop_after is not None and match.step_index >= stop_after: break
    return match, hashes, wait


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--game", required=True); p.add_argument("--work", required=True)
    p.add_argument("--port", type=int, default=8799); p.add_argument("--seed", type=int, default=2026)
    p.add_argument("--screenshots", action="store_true"); p.add_argument("--pace", type=float, default=0.0)
    a = p.parse_args(argv)
    game = str(Path(a.game).resolve()); work = Path(a.work).resolve(); work.mkdir(parents=True, exist_ok=True)
    report = {"platform": platform.platform(), "python": platform.python_version(), "engine": _core.ENGINE_VERSION}

    # reference: the same match against the headless server
    with LocalServer(port=0) as headless, SimulationClient(port=headless.port) as c:
        _, reference, _ = play(c, a.seed, record=False)

    # 1) full match in the game window
    traces = work / "live_traces"
    proc = subprocess.Popen([game, "--live", "--live-port", str(a.port), "--live-trace-dir", str(traces), "--live-exit"],
                            cwd=str(Path(game).parent), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    shots = {"dir": work} if a.screenshots else None
    try:
        with connect(a.port) as client, connect(a.port, name="observer") as observer:
            time.sleep(2.0)                                   # let the window finish its start-up fade
            match, hashes, wait = play(client, a.seed, record=True, delay_at=600, observer=observer, pace=a.pace, shots=shots)
            report["full_match"] = {"steps": len(hashes), "category": match.category, "result": match.result(),
                                    "identical_to_headless": hashes == reference, "policy_delay": wait}
            trace_name = match.last_transition.info["trace"]
            time.sleep(1.0)
            trace_file = match.close()
            report["full_match"]["trace"] = trace_name or trace_file
        code = proc.wait(timeout=60)
        report["full_match"]["game_exit_code"] = code
    finally:
        if proc.poll() is None: proc.kill(); proc.wait(timeout=10); report["full_match"]["killed"] = True
    verify = _core.replay_and_verify(str(traces / report["full_match"]["trace"]))
    report["full_match"]["trace_verified"] = bool(verify["verified"]) and verify["steps"] == verify["step_count"] == len(hashes)

    # 2) viewer closed mid-match
    traces2 = work / "live_traces_closed"
    proc = subprocess.Popen([game, "--live", "--live-port", str(a.port + 1), "--live-trace-dir", str(traces2)],
                            cwd=str(Path(game).parent), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    closed = {}
    try:
        with connect(a.port + 1) as client:
            time.sleep(2.0)
            match, hashes, _ = play(client, a.seed + 1, record=True, stop_after=300)
            closed["windows_closed"] = request_close(proc.pid)
            try:
                for _ in range(600):
                    match.step({"fighter_0": {}}); hashes.append(match.last_transition.info["hash"])
                closed["client_error"] = None
            except (ConnectionError, OSError, TimeoutError) as exc:
                closed["client_error"] = type(exc).__name__
        closed["game_exit_code"] = proc.wait(timeout=60)
    finally:
        if proc.poll() is None: proc.kill(); proc.wait(timeout=10); closed["killed"] = True
    saved = sorted(traces2.glob("*.ufctrace"))
    closed["saved_traces"] = [s.name for s in saved]
    if saved:
        v = _core.replay_and_verify(str(saved[0]))
        body = saved[0].read_text(encoding="utf-8").split("\n---\n", 1)[1].splitlines()
        recorded = [line.split()[-1].rjust(16, "0") for line in body if not line.startswith("END")]
        closed["trace_verified"] = bool(v["verified"]) and v["steps"] == v["step_count"]
        closed["trace_steps"] = v["step_count"]; closed["client_steps"] = len(hashes)
        closed["trace_matches_client"] = recorded == hashes[:len(recorded)] and len(recorded) == len(hashes)
    report["viewer_closed_mid_match"] = closed
    if shots: report["screenshots"] = {k: v for k, v in shots.items() if k != "dir"}

    fm = report["full_match"]
    wait = fm["policy_delay"]
    checks = {
        "full match identical to headless server": fm["identical_to_headless"],
        "policy delay froze the simulation": wait["step_before"] == wait["step_after"] and
                                             wait["fight_seconds_before"] == wait["fight_seconds_after"] > 0 and
                                             wait["round_time_left_before"] == wait["round_time_left_after"],
        "recorded trace verified": fm["trace_verified"],
        "game exit code 0 after --live-exit": fm["game_exit_code"] == 0 and not fm.get("killed"),
        "window close reached a real window": bool(closed.get("windows_closed")),
        "client saw the disconnect": closed.get("client_error") is not None,
        "game exited 0 after window close": closed.get("game_exit_code") == 0 and not closed.get("killed"),
        "partial trace verified and matches the client": bool(closed.get("trace_verified") and closed.get("trace_matches_client")),
    }
    report["checks"] = checks
    report["all_passed"] = all(checks.values())
    print(json.dumps(report, indent=1, default=str))
    return 0 if report["all_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
