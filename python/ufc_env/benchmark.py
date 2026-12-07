"""Research benchmark runner (docs/BENCHMARK_PROTOCOL.md).

    ufc-bench run benchmark.toml --out runs/bench [--workers 4]
    ufc-bench plan benchmark.toml                       # conditions and schedule sizes, nothing is run

A benchmark is a versioned protocol: a ``[base]`` evaluation configuration and ``[[conditions]]`` that each
override parts of it. Every condition runs on the canonical evaluator (ufc-eval: identities, side pairs,
duplicate handling, workers); metrics come from the shared summary (``metrics_v2``). Comparisons:

- ``robustness``: paired with ``baseline`` (a clean condition) on identical fixtures (same agents, fighters,
  root seed and side); clean vs perturbed win rate of ``focus``, absolute and relative change, paired
  bootstrap interval, failures and truncations of both.
- ``adaptation``: the condition also runs once more truncated at ``switch_step`` (deterministic simulation:
  the first ``switch_step`` steps are identical), so per fixture the pre- and post-switch segments are exact;
  reports the focus agent's damage differential per minute before / after the switch, versus ``control`` (the
  same with a non-switching opponent). Bouts that ended before the switch are excluded and counted.
- ``generalization`` / ``clean``: per-condition summaries (per opponent, fighter, side) with the partition label.
"""
from __future__ import annotations

import argparse
import copy
import json
from pathlib import Path
import sys
import time
import tomllib

import numpy as np

from .evaluation import compute_summary, run_evaluation, schedule_with_report
from .metrics import METRICS_VERSION, bootstrap_ci, paired_difference, rate

KINDS = ("clean", "robustness", "generalization", "adaptation")
BENCH_VERSION = 1


def _merge(base: dict, over: dict) -> dict:
    out = copy.deepcopy(base)
    for k, v in over.items():
        out[k] = _merge(out[k], v) if isinstance(v, dict) and isinstance(out.get(k), dict) and k not in ("perturbation", "visual") else copy.deepcopy(v)
    return out


def load(path: str | Path) -> dict:
    with open(path, "rb") as f: return tomllib.load(f)


def conditions(bench: dict) -> list[dict]:
    if "base" not in bench or not bench.get("conditions"): raise ValueError("benchmark needs [base] and [[conditions]]")
    names = set()
    out = []
    for c in bench["conditions"]:
        if c.get("kind") not in KINDS: raise ValueError(f"condition kind must be one of {KINDS}")
        if c["name"] in names: raise ValueError(f"duplicate condition {c['name']!r}")
        names.add(c["name"])
        cfg = _merge(bench["base"], c.get("overrides", {}))
        if c["kind"] == "robustness" and c.get("baseline") not in names: raise ValueError("robustness needs an earlier baseline condition")
        if c["kind"] == "adaptation" and not isinstance(c.get("switch_step"), int): raise ValueError("adaptation needs switch_step")
        out.append({**c, "config": cfg})
    return out


def _rows(d: Path) -> list[dict]:
    return [json.loads(l) for l in (d / "matches.jsonl").read_text(encoding="utf-8").splitlines()]


def _fixture(r: dict) -> tuple:
    return (r["agent_a"], r["agent_b"], r["fighter_a"], r["fighter_b"], r["root_seed"], r["a_side"])


def _score(r: dict, focus: str) -> float | None:
    if r["category"] != "natural": return None
    label = "a" if r["agent_a"] == focus else "b" if r["agent_b"] == focus else None
    return None if label is None else {"W": 1.0, "D": 0.5, "L": 0.0}[r[f"outcome_{label}"]]


def _efficiency(rows: list[dict], wall: float) -> dict:
    lat = [r[f"latency_{l}"] for r in rows for l in ("a", "b") if r.get(f"latency_{l}", {}).get("count")]
    return {"matches": len(rows), "wall_seconds": wall, "matches_per_second": rate(len(rows), wall),
            "steps_per_second": rate(sum(r["steps"] for r in rows), wall),
            "latency_seconds": {"mean_of_match_means": float(np.mean([x["mean"] for x in lat])) if lat else None,
                                "p95_of_match_p95": float(np.percentile([x["p95"] for x in lat], 95)) if lat else None,
                                "max": max(x["max"] for x in lat) if lat else None,
                                "note": "p95_of_match_p95 is not a pooled percentile"}}


def _segments(full: list[dict], pre: list[dict], focus: str, switch_step: int) -> dict:
    """Damage differential per minute of fight time before and after the switch, per fixture (exact split)."""
    pre_by = {_fixture(r): r for r in pre}
    out = {"used": 0, "ended_before_switch": 0, "pre": [], "post": []}
    for r in full:
        label = "a" if r["agent_a"] == focus else "b" if r["agent_b"] == focus else None
        p = pre_by.get(_fixture(r))
        if label is None or p is None: continue
        if r["steps"] <= switch_step: out["ended_before_switch"] += 1; continue
        other = "b" if label == "a" else "a"
        def diff(row): return row[f"stats_{label}"]["damage_dealt"] - row[f"stats_{label}"]["damage_taken"]
        t_pre, t_post = p["simulated_seconds"], r["simulated_seconds"] - p["simulated_seconds"]
        if t_pre <= 0 or t_post <= 0: continue
        out["pre"].append(60 * diff(p) / t_pre); out["post"].append(60 * (diff(r) - diff(p)) / t_post)
        out["used"] += 1
    for k in ("pre", "post"):
        v = np.array(out[k]); out[f"{k}_mean"] = float(v.mean()) if v.size else None
        out[f"{k}_ci95"] = bootstrap_ci(v) if v.size >= 2 else None
        del out[k]
    return out


def run(bench: dict, out: str | Path, workers: int = 1) -> dict:
    conds = conditions(bench)
    out = Path(out)
    if (out / "benchmark.json").exists(): raise FileExistsError("Output already contains a benchmark; choose a new directory")
    out.mkdir(parents=True, exist_ok=True)
    proto = bench.get("protocol", {})
    focus = proto.get("focus")
    report = {"benchmark_version": BENCH_VERSION, "metrics_version": METRICS_VERSION, "protocol": proto,
              "label": proto.get("label", "smoke / infrastructure check" if proto.get("smoke", True) else "research protocol"),
              "conditions": {}, "comparisons": {}}
    rows_by = {}
    controls = {c["control"]: c["switch_step"] for c in conds if c["kind"] == "adaptation" and c.get("control")}
    for c in conds:
        started = time.perf_counter()
        manifest = run_evaluation(c["config"], out / c["name"], workers=workers)
        wall = time.perf_counter() - started
        rows = _rows(out / c["name"]); rows_by[c["name"]] = rows
        summary = compute_summary(rows)
        entry = {"kind": c["kind"], "partition": c.get("partition"), "description": c.get("description"),
                 "status": manifest["status"], "categories": summary["categories"], "overall": summary["overall"],
                 "by_opponent": summary["by_opponent"], "by_fighter": summary["by_fighter"],
                 "finish_methods": summary["finish_methods"], "grappling": summary.get("grappling"),
                 "efficiency": _efficiency(rows, wall), "perturbation": c["config"].get("perturbation"),
                 "observation_mode": c["config"].get("observation_mode", "state")}
        split = c["switch_step"] if c["kind"] == "adaptation" else controls.get(c["name"])
        if split:
            pre_cfg = copy.deepcopy(c["config"]); pre_cfg["max_steps"] = split
            run_evaluation(pre_cfg, out / f"{c['name']}__pre_switch", workers=workers)
            entry["segments"] = _segments(rows, _rows(out / f"{c['name']}__pre_switch"), c.get("focus", focus), split)
        report["conditions"][c["name"]] = entry
    for c in conds:
        f = c.get("focus", focus)
        if c["kind"] == "robustness" and f:
            clean = {_fixture(r): s for r in rows_by[c["baseline"]] for s in [_score(r, f)] if s is not None}
            pert = {_fixture(r): s for r in rows_by[c["name"]] for s in [_score(r, f)] if s is not None}
            cw, pw = (np.mean(list(clean.values())) if clean else None), (np.mean(list(pert.values())) if pert else None)
            report["comparisons"][c["name"]] = {
                "kind": "robustness", "focus": f, "baseline": c["baseline"],
                "clean_score": cw, "perturbed_score": pw,
                "absolute_change": (pw - cw) if cw is not None and pw is not None else None,
                "relative_change": ((pw - cw) / cw) if cw else None,
                "paired": paired_difference(clean, pert),
                "baseline_categories": report["conditions"][c["baseline"]]["categories"],
                "perturbed_categories": report["conditions"][c["name"]]["categories"],
                "score": "W 1, D 0.5, L 0 over natural bouts of the focus agent"}
        if c["kind"] == "adaptation" and c.get("control") in report["conditions"]:
            report["comparisons"][c["name"]] = {"kind": "adaptation", "focus": f, "switch_step": c["switch_step"],
                                                "switching": report["conditions"][c["name"]].get("segments"),
                                                "control": report["conditions"][c["control"]].get("segments"),
                                                "effective_response": "post-switch damage differential per minute of the focus agent, "
                                                                      "compared with the same segment against the non-switching control"}
    (out / "benchmark.json").write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
    return report


def plan(bench: dict) -> dict:
    return {c["name"]: {"kind": c["kind"], "jobs": len(schedule_with_report(c["config"])[0]),
                        "extra_pre_switch_run": c["kind"] == "adaptation"} for c in conditions(bench)}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="ufc-bench", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("config"); r.add_argument("--out", required=True); r.add_argument("--workers", type=int, default=1)
    p = sub.add_parser("plan"); p.add_argument("config")
    a = ap.parse_args(argv)
    bench = load(a.config)
    if a.cmd == "plan": print(json.dumps(plan(bench), indent=1)); return 0
    rep = run(bench, a.out, a.workers)
    print(json.dumps({"conditions": {k: v["categories"] for k, v in rep["conditions"].items()},
                      "comparisons": {k: {kk: vv for kk, vv in v.items() if kk in ("clean_score", "perturbed_score", "absolute_change", "paired")}
                                      for k, v in rep["comparisons"].items()}}, indent=1, default=str))
    return 0


if __name__ == "__main__":
    sys.exit(main())
