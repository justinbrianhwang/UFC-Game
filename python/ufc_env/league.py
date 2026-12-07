"""Local AI league: round robin and knockout on the canonical evaluator (docs/AI_LEAGUE.md).

    ufc-league run league.toml --out runs/league [--workers 4]

Participants are agent specs (or ``model = "registry-name"``). Every fixture is an ordinary ``ufc-eval``
schedule (same gameplay identities, side swaps, duplicate handling, worker isolation and rows); standings,
Elo and the head-to-head matrix are computed from those rows in schedule order, so worker completion order
never changes them. Truncated and failed bouts are reported and never produce a winner.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
import copy
import itertools
import json
import math
from pathlib import Path
import sys
import tomllib

from .evaluation import run_evaluation, wilson

ELO_INITIAL = 1000.0
ELO_K = 24.0
SCORE = {"W": 1.0, "D": 0.5, "L": 0.0}


def validate(config: dict) -> dict:
    c = copy.deepcopy(config)
    parts = c.get("participants")
    if not isinstance(parts, dict) or len(parts) < 2: raise ValueError("league needs at least two participants")
    fmt = c.get("format", "round_robin")
    if fmt not in ("round_robin", "knockout"): raise ValueError("format must be round_robin or knockout")
    if fmt == "knockout" and len(parts) & (len(parts) - 1): raise ValueError("knockout needs a power-of-two number of participants")
    if not isinstance(c.get("seeds", []), list) or not c.get("seeds"): raise ValueError("seeds list required")
    return c


def _eval_config(league: dict, pairs: list[tuple[str, str]], seeds: list[int]) -> dict:
    keys = ("ruleset", "rounds", "max_steps", "reward", "observation_mode", "visual", "perturbation", "duplicates")
    cfg = {k: league[k] for k in keys if k in league}
    cfg["agents"] = copy.deepcopy(league["participants"])
    cfg["seeds"] = list(seeds)
    cfg["side_swap"] = league.get("side_swap", True)
    fa, fb = league.get("fighters_a", [7]), league.get("fighters_b", [1])
    cfg["matchups"] = [{"agent_a": a, "agent_b": b, "fighters_a": fa, "fighters_b": fb} for a, b in pairs]
    return cfg


def _rows(out: Path) -> list[dict]:
    return [json.loads(l) for l in (out / "matches.jsonl").read_text(encoding="utf-8").splitlines()]


def elo(rows: list[dict], names: list[str]) -> dict:
    """Sequential Elo in schedule order (row id order); only natural results count."""
    rating = {n: ELO_INITIAL for n in names}
    counted = 0
    for r in sorted(rows, key=lambda r: r["id"]):
        if r["category"] != "natural": continue
        a, b = r["agent_a"], r["agent_b"]
        ea = 1.0 / (1.0 + 10 ** ((rating[b] - rating[a]) / 400.0))
        sa = SCORE[r["outcome_a"]]
        rating[a] += ELO_K * (sa - ea); rating[b] += ELO_K * ((1 - sa) - (1 - ea))
        counted += 1
    return {"initial": ELO_INITIAL, "k": ELO_K, "order": "schedule order (match id)", "counted_bouts": counted,
            "excluded": "truncated and failed bouts", "ratings": rating}


def standings(rows: list[dict], names: list[str]) -> dict:
    table = {n: {"W": 0, "D": 0, "L": 0, "truncated": 0, "failed": 0, "bouts": 0} for n in names}
    h2h: dict = defaultdict(lambda: {"W": 0, "D": 0, "L": 0, "truncated": 0, "failed": 0})
    for r in rows:
        a, b = r["agent_a"], r["agent_b"]
        for x, y, label in ((a, b, "a"), (b, a, "b")):
            table[x]["bouts"] += 1
            if r["category"] == "natural":
                o = r[f"outcome_{label}"]; table[x][o] += 1; h2h[(x, y)][o] += 1
            else:
                table[x][r["category"]] += 1; h2h[(x, y)][r["category"]] += 1
    for t in table.values():
        n = t["W"] + t["D"] + t["L"]
        t["natural"] = n; t["points"] = t["W"] + 0.5 * t["D"]
        t["win_rate"] = t["W"] / n if n else None; t["win_rate_wilson95"] = wilson(t["W"], n)
    matrix = {}
    for (x, y), v in h2h.items():
        n = v["W"] + v["D"] + v["L"]
        matrix.setdefault(x, {})[y] = {**v, "natural": n, "win_rate": v["W"] / n if n else None, "wilson95": wilson(v["W"], n)}
    return {"table": table, "head_to_head": matrix}


def cycles(matrix: dict, names: list[str]) -> list[dict]:
    """Triples A>B>C>A by head-to-head win rate. Reported as candidates only: small samples do not establish
    non-transitivity; ``supported`` is true only if every lower Wilson bound is above 0.5."""
    out = []
    for a, b, c in itertools.permutations(names, 3):
        if a != min(a, b, c): continue
        edges = [(a, b), (b, c), (c, a)]
        rates = [matrix.get(x, {}).get(y, {}) for x, y in edges]
        if all(r.get("win_rate") is not None and r["win_rate"] > 0.5 for r in rates):
            out.append({"cycle": [a, b, c], "win_rates": [r["win_rate"] for r in rates],
                        "natural_bouts": [r["natural"] for r in rates],
                        "supported": all(r["wilson95"] and r["wilson95"][0] > 0.5 for r in rates)})
    return out


def run_league(config: dict, out: str | Path, workers: int = 1) -> dict:
    league = validate(config)
    out = Path(out)
    if (out / "league.json").exists(): raise FileExistsError("Output already contains a league; choose a new directory")
    out.mkdir(parents=True, exist_ok=True)
    names = list(league["participants"])
    result: dict = {"format": league.get("format", "round_robin"), "participants": names, "seeds": league["seeds"],
                    "side_swap": league.get("side_swap", True), "ruleset": league.get("ruleset", "legacy")}
    if result["format"] == "round_robin":
        pairs = list(itertools.combinations(names, 2))
        run_evaluation(_eval_config(league, pairs, league["seeds"]), out / "fixtures", workers=workers)
        rows = _rows(out / "fixtures")
        s = standings(rows, names)
        result.update(standings=s["table"], head_to_head=s["head_to_head"], elo=elo(rows, names),
                      cycles=cycles(s["head_to_head"], names))
        order = sorted(names, key=lambda n: (-s["table"][n]["points"], -result["elo"]["ratings"][n], names.index(n)))
        natural = sum(t["natural"] for t in s["table"].values()) // 2
        result["natural_bouts"] = natural
        result["ranking"] = order if natural else None      # no natural result: no ranking is claimed
        result["ranking_rule"] = "points (win 1, draw 0.5), then Elo, then participant order"
    else:
        result.update(knockout(league, out, workers))
    (out / "league.json").write_text(json.dumps(result, indent=1, default=str), encoding="utf-8")
    return result


def knockout(league: dict, out: Path, workers: int) -> dict:
    """Single elimination in participant (seeding) order: 1 v N, 2 v N-1, ... Each tie is a series over the
    seeds with side swap; the side with more natural wins advances. A level series gets up to two extra seeds
    (``extra_seeds``); still level (or no natural result at all) -> the tie is unresolved and the bracket
    stops there (no winner is manufactured)."""
    alive = list(league["participants"])
    rounds, all_rows = [], []
    extra = league.get("extra_seeds", [max(league["seeds"]) + 1, max(league["seeds"]) + 2])
    r = 0
    while len(alive) > 1:
        pairs = [(alive[i], alive[len(alive) - 1 - i]) for i in range(len(alive) // 2)]
        nxt, ties = [], []
        for i, (a, b) in enumerate(pairs):
            seeds = list(league["seeds"]); used_extra = []
            series_rows = []
            while True:
                d = out / f"round{r}_tie{i}_{len(used_extra)}"
                run_evaluation(_eval_config(league, [(a, b)], seeds), d, workers=workers)
                series_rows += _rows(d)
                wins = {a: 0, b: 0}
                for row in series_rows:
                    if row["category"] != "natural": continue
                    if row["outcome_a"] == "W": wins[a] += 1
                    elif row["outcome_a"] == "L": wins[b] += 1
                if wins[a] != wins[b] or len(used_extra) >= len(extra): break
                used_extra.append(extra[len(used_extra)]); seeds = [used_extra[-1]]
            natural = sum(row["category"] == "natural" for row in series_rows)
            winner = a if wins[a] > wins[b] else b if wins[b] > wins[a] else None
            ties.append({"pair": [a, b], "wins": wins, "bouts": len(series_rows), "natural_bouts": natural,
                         "extra_seeds": used_extra, "winner": winner,
                         "status": "decided" if winner else "unresolved"})
            all_rows += series_rows
            if winner: nxt.append(winner)
        rounds.append(ties)
        if any(t["status"] == "unresolved" for t in ties):
            return {"bracket": rounds, "champion": None, "complete": False,
                    "stopped": "an unresolved tie (level or no natural result); no winner is manufactured",
                    "elo": elo(all_rows, list(league["participants"]))}
        alive = nxt; r += 1
    return {"bracket": rounds, "champion": alive[0], "complete": True, "elo": elo(all_rows, list(league["participants"]))}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="ufc-league", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("config"); r.add_argument("--out", required=True); r.add_argument("--workers", type=int, default=1)
    a = ap.parse_args(argv)
    with open(a.config, "rb") as f: config = tomllib.load(f)
    from .registry import resolve_models
    config = resolve_models({**config, "agents": config.get("participants", {})})
    config["participants"] = config.pop("agents")
    res = run_league(config, a.out, workers=a.workers)
    print(json.dumps({k: res.get(k) for k in ("format", "ranking", "champion", "complete")} |
                     {"elo": res["elo"]["ratings"] if "elo" in res else None}, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
