"""Shared metric definitions (``metrics_v2``) and statistics for summaries, benchmarks and dashboards.

Every rate states its numerator and denominator; a zero denominator gives ``None`` (undefined), never 0. The
counts come from authoritative engine statistics recorded once per state transition (never per frame or per
substep), so nothing is double counted. Striking metrics keep their 2.3.0 (``metrics_v1``) definitions.
See docs/METRICS.md.
"""
from __future__ import annotations

from collections import defaultdict
from typing import Iterable

import numpy as np

METRICS_VERSION = "metrics_v2"
GROUND = ("full_guard", "half_guard", "side_control", "mount", "back_control")


def rate(num: float, den: float) -> float | None:
    return float(num) / float(den) if den else None


def grappling_metrics(entries: Iterable[tuple[dict, str]]) -> dict | None:
    """Totals and rates for one agent over (row, label) entries that carry ``grappling_<label>``."""
    tot: dict = defaultdict(float); opp: dict = defaultdict(float)
    top = defaultdict(float); bottom = defaultdict(float)
    n = 0; seconds = 0.0
    for r, label in entries:
        other = "b" if label == "a" else "a"
        g, o = r.get(f"grappling_{label}"), r.get(f"grappling_{other}")
        if not g or not o: continue
        n += 1; seconds += float(r.get("simulated_seconds") or 0.0)
        for k, v in g.items():
            if isinstance(v, (int, float)): tot[k] += v
        for k, v in o.items():
            if isinstance(v, (int, float)): opp[k] += v
        for p in GROUND:
            top[p] += g.get("top_seconds", {}).get(p, 0.0); bottom[p] += g.get("bottom_seconds", {}).get(p, 0.0)
    if n == 0: return None
    return {
        "matches": n, "fight_seconds": seconds,
        "clinch": {"attempts": tot["clinch_attempts"], "entries": tot["clinch_entries"],
                   "entry_rate": rate(tot["clinch_entries"], tot["clinch_attempts"]),
                   "control_seconds": tot["clinch_control_seconds"], "breaks": tot["clinch_breaks"]},
        "takedowns": {"attempts": tot["takedown_attempts"], "landed": tot["takedowns_landed"],
                      "success_rate": rate(tot["takedowns_landed"], tot["takedown_attempts"]),
                      "opponent_attempts": opp["takedown_attempts"], "defended": tot["takedowns_defended"],
                      "defense_rate": rate(tot["takedowns_defended"], opp["takedown_attempts"]),
                      "sprawl_attempts": tot["takedown_defense_attempts"]},
        "ground": {"top_seconds": tot["ground_top_seconds"], "bottom_seconds": tot["ground_bottom_seconds"],
                   "top_seconds_by_position": dict(top), "bottom_seconds_by_position": dict(bottom),
                   "advances": tot["advances"], "advance_attempts": tot["advance_attempts"],
                   "sweeps": tot["sweeps"], "sweep_attempts": tot["sweep_attempts"], "sweep_rate": rate(tot["sweeps"], tot["sweep_attempts"]),
                   "reversals": tot["reversals"], "escapes": tot["escapes"], "escape_attempts": tot["escape_attempts"],
                   "escape_rate": rate(tot["escapes"], tot["escape_attempts"]),
                   "stand_ups": tot["stand_ups"], "stand_up_attempts": tot["stand_up_attempts"],
                   "stand_up_rate": rate(tot["stand_ups"], tot["stand_up_attempts"])},
        "ground_strikes": {"attempted": tot["ground_strikes_attempted"], "landed": tot["ground_strikes_landed"],
                           "landed_rate": rate(tot["ground_strikes_landed"], tot["ground_strikes_attempted"]),
                           "damage": tot["ground_strike_damage"]},
        "submissions": {"attempts": tot["submission_attempts"], "finishes": tot["submission_finishes"],
                        "finish_rate": rate(tot["submission_finishes"], tot["submission_attempts"]),
                        "escaped_opponent_attempts": tot["submission_escapes"],
                        "opponent_attempts": opp["submission_attempts"],
                        "escape_rate": rate(tot["submission_escapes"], opp["submission_attempts"])},
        "other": {"feints": tot["feints"], "stance_switches": tot["stance_switches"], "rejected_actions": tot["rejected_actions"],
                  "cage_pinned_seconds": tot["cage_pinned_seconds"]},
        "per_match": {"takedowns_landed": tot["takedowns_landed"] / n, "submission_attempts": tot["submission_attempts"] / n,
                      "top_seconds": tot["ground_top_seconds"] / n},
    }


def bootstrap_ci(values: np.ndarray, clusters: np.ndarray | None = None, *, b: int = 2000, seed: int = 0,
                 stat=np.mean, level: float = 0.95) -> list[float] | None:
    """Percentile bootstrap of ``stat(values)``; with ``clusters`` whole clusters are resampled (cluster
    bootstrap: e.g. all bouts of one root seed or one side-swapped pair stay together)."""
    values = np.asarray(values, dtype=float)
    if values.size == 0: return None
    rng = np.random.default_rng([seed, 0xB007])
    if clusters is None: clusters = np.arange(values.size)
    ids = np.unique(clusters); groups = [values[clusters == c] for c in ids]
    if len(groups) < 2: return None
    stats = []
    for _ in range(b):
        pick = rng.integers(0, len(groups), len(groups))
        stats.append(stat(np.concatenate([groups[i] for i in pick])))
    lo, hi = np.percentile(stats, [(1 - level) / 2 * 100, (1 + level) / 2 * 100])
    return [float(lo), float(hi)]


def paired_difference(a: dict, b: dict, *, b_samples: int = 2000, seed: int = 0) -> dict:
    """Paired comparison of per-unit scores (dict unit -> score) present in both conditions: mean difference
    (b - a) with a bootstrap interval over units. Units missing from either side are counted, not imputed."""
    common = sorted(set(a) & set(b))
    d = np.array([b[k] - a[k] for k in common], dtype=float)
    return {"units": len(common), "missing": len(set(a) ^ set(b)),
            "mean_difference": float(d.mean()) if d.size else None,
            "ci95": bootstrap_ci(d, b=b_samples, seed=seed) if d.size >= 2 else None,
            "note": "a non-significant difference is not evidence of equivalence"}
