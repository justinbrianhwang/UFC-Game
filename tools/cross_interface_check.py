"""Cross-interface equivalence check: one seeded action sequence through every interface that can drive a match.

    python tools/cross_interface_check.py --work DIR [--trace-verify PATH] [--game PATH] [--seeds 11 12 13]

For each ruleset (legacy, advanced) and seed, a reference match is played with ``MatchSession`` (pybind11,
state observations) by two independent seeded random policies that submit simultaneous actions. The policy
of the advanced ruleset favours grappling, so stance switches, feints, clinch, takedowns, all ground
positions, ground strikes and submissions occur. The recorded action pairs are then replayed open-loop
through the other interfaces, and per-step state hashes (``hashObservation`` / ``hashObservationV2``),
rewards, events, final statistics, result and termination category are compared exactly:

  * ``matchsession_rgb`` / ``matchsession_multimodal``: the same session with image observations;
  * ``pettingzoo``: ``UFCParallelEnv`` (official wrapper, simultaneous actions);
  * ``tcp``: the local server (C++ ``LiveServer``) over a loopback socket, both sides external;
  * ``tcp_viewer_attached``: the same with an observer connection polling ``observe`` and ``frame`` between
    steps (viewing must not change the match);
  * ``cpp_trace_verify``: the reference trace re-simulated by the standalone C++ ``trace_verify`` executable
    (no Python), which checks the state hash of every step;
  * ``game_live`` (with ``--game``): the graphical game's live mode (``--live``), which hosts the same
    ``LiveServer`` inside the rendering loop.

Rewards: the C++ core produces state, statistics and events; rewards are computed in Python from them by the
same ``RewardConfig`` / ``AdvancedRewardConfig`` code on both the direct and the TCP path (the server sends the
statistics and observations; the client computes rewards locally). Equivalent configuration is ensured by
passing the same fighters, rounds, ruleset, seed, policy seeds and max_steps to every interface.

Exit code 0 only if every comparison is identical. The JSON report states compiler/OS/CPU of this build; the
result is a within-build, cross-interface statement, not a cross-platform one.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import platform
import subprocess
import sys
import time

import numpy as np

from ufc_env import _core
from ufc_env.client import SimulationClient
from ufc_env.core import MatchSession
from ufc_env.pettingzoo_env import UFCParallelEnv
from ufc_env.schema import GRAPPLE_ACTIONS, GROUND_POSITIONS, POSITIONS, SUBMISSIONS
from ufc_env.server import LocalServer

FIGHTERS = {"legacy": (0, 5), "advanced": (6, 7)}
MAX_STEPS = 12000


class RandomPolicy:
    """Seeded random actions from the public observation; the advanced variant prefers grappling."""
    def __init__(self, seed: int, advanced: bool):
        self.rng = np.random.default_rng(seed); self.advanced = advanced
        self.held, self.hold_left, self.where = "none", 0, None

    def act(self, obs) -> dict:
        r = self.rng
        a = {"moveDir": float(r.choice([-1, 0, 1, 1, 1])), "guard": int(r.random() < 0.15),
             "fastStep": int(r.random() < 0.05), "slip": int(r.random() < 0.03), "duck": int(r.random() < 0.03)}
        if r.random() < 0.25: a.update(hasAttack=1, attack=int(r.integers(0, 11)))
        if not self.advanced: return a
        d = obs.to_dict()
        where = "ground" if d["position.ground"] else "clinch" if d["position.clinch"] else "standing"
        if where != self.where: self.hold_left = 0; self.where = where
        if where != "standing":
            # held actions (control/advance, escape, stand-up, disengage) need to be kept for a while to complete
            if self.hold_left <= 0:
                if where == "ground" and d["self.ground_role.top"]:
                    options = ["control", "control", "control", "ground_strike", "choke", "armbar"]
                elif where == "ground":
                    options = ["sweep", "escape", "stand_up", "defend_submission", "ground_strike", "control"]
                else:
                    options = ["control", "control", "takedown", "disengage", "defend_takedown"]
                self.held = str(r.choice(options)); self.hold_left = int(r.integers(20, 150))
            self.hold_left -= 1
            a["grapple"] = self.held
        else:
            near = abs(d["self.signed_distance"]) * 1420 < 170
            if near and r.random() < 0.25: a["grapple"] = str(r.choice(["clinch_enter", "takedown", "defend_takedown"]))
            a["switchStance"] = int(r.random() < 0.01)
            if r.random() < 0.03: a.update(feint=1, hasAttack=0, attack=int(r.integers(0, 6)))
        return a


def state_hash(session: MatchSession) -> int:
    return session.native.advanced_hash() if session.ruleset == "advanced" else _core.hash_observation(session.raw)


def reference(ruleset: str, seed: int, trace: Path) -> dict:
    s = MatchSession(*FIGHTERS[ruleset], max_steps=MAX_STEPS, ruleset=ruleset)
    obs = s.reset(seed)
    s.native.start_recording(f"cross-interface {ruleset} {seed}", "")
    pol = [RandomPolicy(p, ruleset == "advanced") for p in s.seeds["policies"]]
    out = {"actions": [], "hashes": [], "rewards": [], "events": [], "coverage": {}}
    seen = {"positions": set(), "ground": set(), "submissions": set(), "grapple_sent": set(), "events": {}}
    while s.category == "running":
        acts = (pol[0].act(obs[0]), pol[1].act(obs[1]))
        t = s.step(acts); obs = t.observations
        out["actions"].append(acts); out["hashes"].append(state_hash(s)); out["rewards"].append(t.rewards)
        out["events"].append(t.info.get("events", []))
        if ruleset == "advanced":
            adv = s.raw.to_dict()["advanced"]
            seen["positions"].add(POSITIONS[adv["position"]])
            if adv["position"] == 2: seen["ground"].add(GROUND_POSITIONS[adv["ground"] - 1])   # native enum: 0 = none
            if adv["submission"]: seen["submissions"].add(SUBMISSIONS[adv["submission"]])
            for a in acts:
                if a.get("grapple"): seen["grapple_sent"].add(a["grapple"])
                if a.get("switchStance"): seen["grapple_sent"].add("(stance switch)")
                if a.get("feint"): seen["grapple_sent"].add("(feint)")
            for e in t.info["events"]: seen["events"][e] = seen["events"].get(e, 0) + 1
    s.native.save_trace(str(trace))
    out.update(category=s.category, result=s.native.result(), stats=[s.native.stats(i) for i in range(2)],
               steps=s.steps, seeds=s.seeds)
    if ruleset == "advanced":
        out["grappling"] = [s.native.grappling(i) for i in range(2)]
        out["coverage"] = {k: sorted(v) if isinstance(v, set) else dict(sorted(v.items())) for k, v in seen.items()}
    s.close()
    return out


def replay_session(ruleset, seed, ref, mode):
    s = MatchSession(*FIGHTERS[ruleset], max_steps=MAX_STEPS, ruleset=ruleset, observation_mode=mode)
    s.reset(seed)
    h, r, ev = [], [], []
    for acts in ref["actions"]:
        t = s.step(acts); h.append(state_hash(s)); r.append(t.rewards); ev.append(t.info.get("events", []))
        if s.category != "running": break
    res = {"hashes": h, "rewards": r, "events": ev, "category": s.category, "result": s.native.result(),
           "stats": [s.native.stats(i) for i in range(2)]}
    s.close()
    return res


def replay_pettingzoo(ruleset, seed, ref):
    env = UFCParallelEnv(*FIGHTERS[ruleset], max_steps=MAX_STEPS, ruleset=ruleset)
    env.reset(seed=seed)
    h, r = [], []
    for a0, a1 in ref["actions"]:
        _, rew, term, trunc, _ = env.step({"fighter_0": a0, "fighter_1": a1})
        h.append(state_hash(env.session)); r.append((rew["fighter_0"], rew["fighter_1"]))
        if term["fighter_0"] or trunc["fighter_0"]: break
    res = {"hashes": h, "rewards": r, "category": env.session.category, "result": env.session.native.result(),
           "stats": [env.session.native.stats(i) for i in range(2)]}
    env.close()
    return res


def event_name(code: int) -> str:
    return str(_core.EventType(code)).split(".")[-1]


def replay_tcp(client, ruleset, seed, ref, observer=None):
    m = client.create_match(*FIGHTERS[ruleset], max_steps=MAX_STEPS, ruleset=ruleset, record=True,
                            render=observer is not None)
    m.reset(seed)
    if m.seeds["policies"] != ref["seeds"]["policies"]: raise RuntimeError("policy seeds differ")
    h, r, ev, frames = [], [], [], 0
    for i, (a0, a1) in enumerate(ref["actions"]):
        t = m.step({"fighter_0": a0, "fighter_1": a1})
        h.append(int(t.info["hash"], 16)); r.append((t.rewards["fighter_0"], t.rewards["fighter_1"]))
        ev.append([event_name(e["type"]) for e in t.info["events"]])
        if observer is not None and i % 50 == 0:
            observer.request("observe", session=m.id)
            m.frame(64, 64); frames += 1
        if m.done: break
    res = {"hashes": h, "rewards": r, "events": ev, "category": m.category, "result": m.result(),
           "stats": m.stats, "trace": t.info.get("trace"), "frames_fetched": frames}
    m.close()
    return res


def compare(ref, other, *, events=True) -> dict:
    n = min(len(ref["hashes"]), len(other["hashes"]))
    first = next((i for i in range(n) if ref["hashes"][i] != other["hashes"][i]), None)
    out = {"steps": len(other["hashes"]), "same_length": len(ref["hashes"]) == len(other["hashes"]),
           "hashes_identical": first is None and len(ref["hashes"]) == len(other["hashes"]),
           "first_hash_difference": first,
           "rewards_identical": [tuple(map(float, x)) for x in ref["rewards"]] == [tuple(map(float, x)) for x in other["rewards"]],
           "category_identical": ref["category"] == other["category"],
           "result_identical": _norm(ref["result"]) == _norm(other["result"])}
    ref_stats = ref["stats"]
    if "grappling" in ref and other["stats"] and "grappling" in other["stats"][0]:   # live stats carry grappling inline
        ref_stats = _subset([dict(ref["stats"][i], grappling=ref["grappling"][i]) for i in range(2)], other["stats"])
        out["live_grappling_fields"] = f"{len(other['stats'][0]['grappling'])} of {len(ref['grappling'][0])}"
    out["stats_identical"] = _norm(ref_stats) == _norm(other["stats"])
    if not out["result_identical"]: out["result_values"] = [ref["result"], other["result"]]
    if not out["stats_identical"]: out["stats_values"] = [_norm(ref_stats), _norm(other["stats"])]
    if events and "events" in other and ref["events"] and any(ref["events"]):
        out["events_identical"] = ref["events"] == other["events"]
    out["identical"] = all(v for k, v in out.items() if k.endswith("_identical") or k == "same_length")
    return out


def _norm(value):
    """Canonical form for comparison: every number as the float32 the engine holds (the live protocol sends
    float32 values as 9-significant-digit text, which round-trips float32 exactly; the direct path widens
    them to float64)."""
    if isinstance(value, dict): return {k: _norm(v) for k, v in sorted(value.items())}
    if isinstance(value, (list, tuple)): return [_norm(v) for v in value]
    if isinstance(value, bool) or value is None or isinstance(value, str): return value
    return float(np.float32(value))


def _subset(ref, other):
    """Restrict ref dicts to the keys present in other (live grappling stats are a subset of the native ones)."""
    if isinstance(ref, dict) and isinstance(other, dict): return {k: _subset(ref[k], other[k]) for k in other if k in ref}
    if isinstance(ref, list) and isinstance(other, list) and len(ref) == len(other):
        return [_subset(a, b) for a, b in zip(ref, other)]
    return ref


def connect(port, timeout=60.0, name="cross_interface"):
    deadline = time.monotonic() + timeout
    while True:
        try: return SimulationClient(port=port, timeout=30, name=name)
        except OSError:
            if time.monotonic() > deadline: raise
            time.sleep(0.25)


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--work", required=True); p.add_argument("--seeds", type=int, nargs="+", default=[11, 12, 13])
    p.add_argument("--trace-verify", help="path to the C++ trace_verify executable")
    p.add_argument("--game", help="path to UFC_Championship (adds the graphical live path)")
    p.add_argument("--port", type=int, default=8817)
    a = p.parse_args(argv)
    work = Path(a.work).resolve(); work.mkdir(parents=True, exist_ok=False)
    report = {"platform": platform.platform(), "machine": platform.machine(), "processor": platform.processor(),
              "python": platform.python_version(), "engine": _core.ENGINE_VERSION, "build_id": _core.build_id() if hasattr(_core, "build_id") else None,
              "scope": "within-build, cross-interface (one build of the core, one machine)", "runs": []}
    game = None
    if a.game:
        traces = work / "game_traces"
        game = subprocess.Popen([str(Path(a.game).resolve()), "--live", "--live-port", str(a.port), "--live-trace-dir",
                                 str(traces)], cwd=str(Path(a.game).resolve().parent),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        gclient = connect(a.port) if game else None
        if gclient: time.sleep(2.0)
        with LocalServer(port=0, trace_dir=str(work / "server_traces")) as srv, \
                SimulationClient(port=srv.port, timeout=30) as c, SimulationClient(port=srv.port, timeout=30) as obs:
            for ruleset in ("legacy", "advanced"):
                for seed in a.seeds:
                    trace = work / f"reference_{ruleset}_{seed}.ufctrace"
                    t0 = time.perf_counter(); ref = reference(ruleset, seed, trace)
                    run = {"ruleset": ruleset, "seed": seed, "fighters": FIGHTERS[ruleset], "steps": ref["steps"],
                           "category": ref["category"], "result": ref["result"], "coverage": ref["coverage"],
                           "reference_seconds": round(time.perf_counter() - t0, 3), "comparisons": {}}
                    cmp = run["comparisons"]
                    for mode in ("rgb", "multimodal"):
                        cmp[f"matchsession_{mode}"] = compare(ref, replay_session(ruleset, seed, ref, mode))
                    cmp["pettingzoo"] = compare(ref, replay_pettingzoo(ruleset, seed, ref), events=False)
                    tcp = replay_tcp(c, ruleset, seed, ref)
                    cmp["tcp"] = compare(ref, tcp)
                    v = _core.replay_and_verify(str(work / "server_traces" / tcp["trace"])) if tcp["trace"] else {}
                    cmp["tcp"]["server_trace_verified"] = bool(v.get("verified"))
                    cmp["tcp"]["identical"] = cmp["tcp"]["identical"] and cmp["tcp"]["server_trace_verified"]
                    cmp["tcp_viewer_attached"] = compare(ref, replay_tcp(c, ruleset, seed, ref, observer=obs))
                    if a.trace_verify:
                        pr = subprocess.run([str(Path(a.trace_verify).resolve()), str(trace)], capture_output=True, text=True)
                        cmp["cpp_trace_verify"] = {"exit_code": pr.returncode, "output": pr.stdout.strip()[-300:],
                                                   "identical": pr.returncode == 0}
                    if gclient:
                        g = replay_tcp(gclient, ruleset, seed, ref)
                        cmp["game_live"] = compare(ref, g)
                    if ruleset == "advanced":
                        run["grappling"] = ref["grappling"]
                    run["all_identical"] = all(x["identical"] for x in cmp.values())
                    report["runs"].append(run)
                    print(f"{ruleset} seed {seed}: {ref['steps']} steps {ref['category']} "
                          f"{'OK' if run['all_identical'] else 'DIFFERENT'} ({', '.join(cmp)})", flush=True)
        if gclient:
            gclient.close()
    finally:
        if game is not None:
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            from window_close import request_close
            report["game_window_closed"] = bool(request_close(game.pid))
            try: report["game_exit_code"] = game.wait(timeout=30)
            except subprocess.TimeoutExpired:
                game.kill(); game.wait(timeout=10); report["game_exit_code"] = "killed"
    report["all_identical"] = all(r["all_identical"] for r in report["runs"])
    (work / "report.json").write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
    print("ALL IDENTICAL" if report["all_identical"] else "DIFFERENCES FOUND")
    return 0 if report["all_identical"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
