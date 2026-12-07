"""Independent re-computation of evaluation, benchmark and league results from their raw rows and traces.

    python tools/research_validation.py --runs DIR [DIR ...] [--league DIR ...] [--dashboard] --out report.json

For every evaluation run directory (``matches.jsonl`` + ``summary.json``; benchmark conditions and league
fixtures are such directories):
  * outcome counts, natural/truncated/failed categories, win rates and Wilson intervals per agent, finish
    methods, mean natural duration and grappling totals/rates are recomputed here from the rows with code
    that does not import the package's summary functions, and compared with ``summary.json``;
  * every recorded trace is re-simulated by the C++ core (``TracePlayer``): every step hash must verify, and
    the final simulated state must equal the row (steps, simulated seconds, round, method, winner side);
  * with ``--dashboard``, the offline dashboard is generated from the directories and every agent's
    W / D / L and win-rate text must appear in it.
For every league directory (``league.json`` + ``fixtures/``): standings, head-to-head counts and the
sequential Elo ratings are recomputed from the fixture rows and compared.

Exit code 0 only if every comparison agrees.
"""
from __future__ import annotations

import argparse
import json
import math
from collections import Counter, defaultdict
from pathlib import Path

from ufc_env import _core

Z = 1.959963984540054
METHODS = {0: "NONE", 1: "KO", 2: "TKO", 3: "SUB", 4: "DECISION", 5: "DRAW"}


def wilson(w, n):
    if n == 0: return None
    p = w / n; d = 1 + Z * Z / n
    c = (p + Z * Z / (2 * n)) / d; h = Z * math.sqrt(p * (1 - p) / n + Z * Z / (4 * n * n)) / d
    return [max(0.0, c - h), min(1.0, c + h)]


def close(a, b, tol=1e-9):
    if a is None or b is None: return a is b
    if isinstance(a, (list, tuple)): return len(a) == len(b) and all(close(x, y, tol) for x, y in zip(a, b))
    return abs(float(a) - float(b)) <= tol * max(1.0, abs(float(a)), abs(float(b)))


def rows_of(d: Path):
    return [json.loads(l) for l in (d / "matches.jsonl").read_text(encoding="utf-8").splitlines() if l.strip()]


def check_run(d: Path) -> dict:
    rows = [r for r in rows_of(d) if not r.get("duplicate_of")]
    summary = json.loads((d / "summary.json").read_text(encoding="utf-8"))
    problems = []
    per = defaultdict(lambda: {"W": 0, "D": 0, "L": 0, "natural": 0, "truncated": 0, "failed": 0, "matches": 0})
    grap = defaultdict(Counter)
    for r in rows:
        for lab, oth in (("a", "b"), ("b", "a")):
            t = per[r[f"agent_{lab}"]]; t["matches"] += 1
            if r["category"] == "natural":
                t["natural"] += 1; t[r[f"outcome_{lab}"]] += 1
            else:
                t[r["category"]] += 1
            g, o = r.get(f"grappling_{lab}"), r.get(f"grappling_{oth}")
            if g and o:
                for k in ("takedown_attempts", "takedowns_landed", "submission_attempts", "submission_finishes",
                          "sweeps", "sweep_attempts", "ground_strikes_landed", "ground_strikes_attempted"):
                    grap[r[f"agent_{lab}"]][k] += g[k]
                grap[r[f"agent_{lab}"]]["opp_takedown_attempts"] += o["takedown_attempts"]
                grap[r[f"agent_{lab}"]]["takedowns_defended"] += g["takedowns_defended"]
    if summary["matches"] != len(rows): problems.append(f"matches {summary['matches']} != {len(rows)}")
    if summary["categories"] != dict(Counter(r["category"] for r in rows)): problems.append("categories differ")
    methods = dict(Counter(r["method"] for r in rows if r["category"] == "natural"))
    if summary["finish_methods"] != methods: problems.append(f"finish methods {summary['finish_methods']} != {methods}")
    nat = [r["simulated_seconds"] for r in rows if r["category"] == "natural"]
    if not close(summary["durations_seconds"]["natural"]["mean"], sum(nat) / len(nat) if nat else None):
        problems.append("mean natural duration differs")
    for agent, t in per.items():
        s = summary["overall"].get(agent)
        if s is None: problems.append(f"{agent} missing"); continue
        got = (s["wins"], s["draws"], s["losses"], s["natural"], s["truncated"], s["failed"], s["matches"])
        want = (t["W"], t["D"], t["L"], t["natural"], t["truncated"], t["failed"], t["matches"])
        if got != want: problems.append(f"{agent} counts {got} != {want}")
        wr = t["W"] / t["natural"] if t["natural"] else None
        if not close(s["win_rate"], wr): problems.append(f"{agent} win rate {s['win_rate']} != {wr}")
        if not close(s["win_rate_wilson95"], wilson(t["W"], t["natural"])): problems.append(f"{agent} Wilson interval differs")
        if agent in grap:
            g = summary.get("grappling", {}).get(agent)
            c = grap[agent]
            if g is None: problems.append(f"{agent} grappling missing"); continue
            pairs = [(g["takedowns"]["attempts"], c["takedown_attempts"]), (g["takedowns"]["landed"], c["takedowns_landed"]),
                     (g["takedowns"]["success_rate"], c["takedowns_landed"] / c["takedown_attempts"] if c["takedown_attempts"] else None),
                     (g["takedowns"]["defense_rate"], c["takedowns_defended"] / c["opp_takedown_attempts"] if c["opp_takedown_attempts"] else None),
                     (g["submissions"]["attempts"], c["submission_attempts"]), (g["submissions"]["finishes"], c["submission_finishes"]),
                     (g["ground"]["sweeps"], c["sweeps"]), (g["ground_strikes"]["landed"], c["ground_strikes_landed"])]
            if not all(close(x, y) for x, y in pairs): problems.append(f"{agent} grappling metrics differ: {pairs}")
    traces = {"recorded": 0, "verified": 0, "state_equals_row": 0}
    for r in rows:
        if not r.get("trace"): continue
        path = d / r["trace"]
        if not path.is_file(): continue
        traces["recorded"] += 1
        p = _core.TracePlayer(str(path))
        while not p.done: p.step_once()
        if p.verified and p.step_index == p.step_count: traces["verified"] += 1
        o = p.observe()
        winner_side = int(o.winner)
        row_winner = None if r["category"] != "natural" else (
            r["a_side"] if r["outcome_a"] == "W" else r["b_side"] if r["outcome_b"] == "W" else -1)
        same = (p.step_index == r["steps"] and close(r["simulated_seconds"], o.fightSeconds, 1e-6) and int(o.round) == r["round"]
                and (r["category"] != "natural" or (METHODS[int(o.method)] == r["method"] and winner_side == row_winner)))
        if same: traces["state_equals_row"] += 1
        else: problems.append(f"trace {r['trace']} final state differs from its row")
    if traces["verified"] != traces["recorded"]: problems.append("a trace did not verify")
    return {"dir": d.name, "rows": len(rows), "agents": sorted(per), "traces": traces, "problems": problems,
            "agrees": not problems, "_per": per}


def check_league(d: Path) -> dict:
    league = json.loads((d / "league.json").read_text(encoding="utf-8"))
    rows = []
    for f in sorted(d.rglob("matches.jsonl")): rows += [r for r in rows_of(f.parent) if not r.get("duplicate_of")]
    names = league["participants"]; problems = []
    table = {n: Counter() for n in names}; h2h = defaultdict(Counter)
    for r in rows:
        for x, y, lab in ((r["agent_a"], r["agent_b"], "a"), (r["agent_b"], r["agent_a"], "b")):
            key = r[f"outcome_{lab}"] if r["category"] == "natural" else r["category"]
            table[x][key] += 1; h2h[(x, y)][key] += 1
    for n in names:
        s = league["standings"][n]
        if (s["W"], s["D"], s["L"], s["truncated"], s["failed"]) != tuple(table[n][k] for k in ("W", "D", "L", "truncated", "failed")):
            problems.append(f"standings of {n} differ")
        if not close(s["points"], table[n]["W"] + 0.5 * table[n]["D"]): problems.append(f"points of {n} differ")
    for (x, y), c in h2h.items():
        s = league["head_to_head"].get(x, {}).get(y)
        if s is None or (s["W"], s["D"], s["L"]) != (c["W"], c["D"], c["L"]): problems.append(f"head-to-head {x} v {y} differs")
    k = league["elo"]["k"]; rating = {n: league["elo"]["initial"] for n in names}; counted = 0
    for r in sorted(rows, key=lambda r: r["id"]):
        if r["category"] != "natural": continue
        a, b = r["agent_a"], r["agent_b"]
        expected = 1 / (1 + 10 ** ((rating[b] - rating[a]) / 400)); score = {"W": 1.0, "D": 0.5, "L": 0.0}[r["outcome_a"]]
        delta = k * (score - expected); rating[a] += delta; rating[b] -= delta; counted += 1
    if counted != league["elo"]["counted_bouts"]: problems.append("Elo bout count differs")
    for n in names:
        if not close(rating[n], league["elo"]["ratings"][n], 1e-9): problems.append(f"Elo of {n}: {league['elo']['ratings'][n]} != {rating[n]}")
    return {"dir": str(d.name), "format": league.get("format"), "bouts": len(rows), "natural": counted,
            "elo_recomputed": rating, "problems": problems, "agrees": not problems}


def check_dashboard(dirs: list[Path], results: list[dict], out: Path) -> dict:
    from ufc_env.dashboard import build_report
    html = build_report([str(d) for d in dirs], out).read_text(encoding="utf-8")
    missing = []
    for res in results:
        for agent, t in res["_per"].items():
            wdl = f"{t['W']} / {t['D']} / {t['L']}"
            rate = f"{100 * t['W'] / t['natural']:.1f}%" if t["natural"] else "n/a"
            if wdl not in html or rate not in html: missing.append(f"{res['dir']}: {agent} {wdl} {rate}")
    return {"file": out.name, "bytes": len(html), "missing": missing, "agrees": not missing}


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--runs", nargs="*", default=[]); p.add_argument("--league", nargs="*", default=[])
    p.add_argument("--dashboard", action="store_true"); p.add_argument("--out", required=True)
    a = p.parse_args(argv)
    run_dirs = []
    for d in map(Path, a.runs):
        run_dirs += sorted({m.parent for m in d.rglob("summary.json") if (m.parent / "matches.jsonl").is_file()})
    runs = [check_run(d) for d in run_dirs]
    leagues = [check_league(Path(d)) for d in a.league]
    report = {"runs": runs, "leagues": leagues}
    if a.dashboard and run_dirs:
        report["dashboard"] = check_dashboard(run_dirs, runs, Path(a.out).with_suffix(".dashboard.html"))
    for r in runs: r.pop("_per")
    report["all_agree"] = all(x["agrees"] for x in runs + leagues) and report.get("dashboard", {"agrees": True})["agrees"]
    Path(a.out).write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
    for r in runs: print(f"run {r['dir']}: {r['rows']} rows, traces {r['traces']}, {'OK' if r['agrees'] else r['problems']}")
    for l in leagues: print(f"league {l['dir']}: {l['bouts']} bouts, {'OK' if l['agrees'] else l['problems']}")
    if "dashboard" in report: print("dashboard:", "OK" if report["dashboard"]["agrees"] else report["dashboard"]["missing"])
    print("ALL AGREE" if report["all_agree"] else "DISAGREEMENT FOUND")
    return 0 if report["all_agree"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
