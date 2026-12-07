"""Repeated-reset and long-run soak check with memory sampling (one process).

    python tools/soak_check.py --out report.json [--resets 2000] [--image-resets 300] [--full-matches 50]

1. ``--resets`` episodes of an advanced-ruleset ``MatchSession`` (state observations), each reset with a new
   explicit seed and stepped 60 times with seeded random actions of both sides;
2. ``--image-resets`` episodes of the same with multimodal observations (CPU rendering every step);
3. ``--full-matches`` complete advanced matches, native AI Hard vs Normal, played to the end (natural finish
   or the 20,000-step limit);
4. the same session object is reused in each phase (reset, not re-created), then closed.
Resident memory (``psutil``) is sampled before and after each phase and at 10 points inside it; the report
gives the growth between the first in-phase sample (after warm-up) and the last. Every episode's first-step
hash is compared with a fresh session for 20 seeds (reset reuse must not leak state between episodes).
Memory numbers are measurements of this run, not limits.
"""
from __future__ import annotations

import argparse
import json
import platform
import time

import numpy as np
import psutil

from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.schema import ACTION_NVECS_V2


def mb() -> float:
    return psutil.Process().memory_info().rss / 2**20


def random_episode(s: MatchSession, seed: int, steps: int) -> int:
    rng = np.random.default_rng(seed)
    s.reset(seed)
    h = None
    for i in range(steps):
        if s.category != "running": break
        s.step(tuple(rng.integers(0, ACTION_NVECS_V2) for _ in range(2)))
        if i == 0: h = s.native.advanced_hash()
    return h


def phase(name, n, fn, report):
    samples = []
    t0 = time.perf_counter()
    for i in range(n):
        fn(i)
        if i % max(1, n // 10) == 0 or i == n - 1: samples.append(round(mb(), 1))
    wall = time.perf_counter() - t0
    report[name] = {"iterations": n, "wall_seconds": round(wall, 1), "rss_mb_samples": samples,
                    "rss_growth_mb_after_warmup": round(samples[-1] - samples[1], 1) if len(samples) > 2 else None}
    print(name, report[name], flush=True)


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True); p.add_argument("--resets", type=int, default=2000)
    p.add_argument("--image-resets", type=int, default=300); p.add_argument("--full-matches", type=int, default=50)
    a = p.parse_args(argv)
    report = {"platform": platform.platform(), "python": platform.python_version(), "rss_mb_start": round(mb(), 1)}
    state = MatchSession(6, 7, ruleset="advanced", max_steps=20000)
    phase("state_resets", a.resets, lambda i: random_episode(state, 1000 + i, 60), report)
    # reuse must not leak: first-step hash after many resets equals a fresh session's
    leaks = 0
    for seed in range(5000, 5020):
        fresh = MatchSession(6, 7, ruleset="advanced", max_steps=20000)
        if random_episode(fresh, seed, 1) != random_episode(state, seed, 1): leaks += 1
        fresh.close()
    report["reset_reuse_equals_fresh_session"] = {"seeds": 20, "different": leaks}
    state.close()
    mm = MatchSession(6, 7, ruleset="advanced", max_steps=20000, observation_mode="multimodal")
    phase("multimodal_resets", a.image_resets, lambda i: random_episode(mm, 3000 + i, 30), report)
    mm.close()
    full = MatchSession(6, 7, agents=(NativeAIAgent("Hard"), NativeAIAgent("Normal")), ruleset="advanced", max_steps=20000)
    categories = {}
    def play(i):
        full.reset(7000 + i)
        while full.category == "running": full.step()
        categories[full.category] = categories.get(full.category, 0) + 1
    phase("full_matches", a.full_matches, play, report)
    report["full_matches"]["categories"] = categories
    full.close()
    report["rss_mb_end"] = round(mb(), 1)
    report["passed"] = leaks == 0
    with open(a.out, "w", encoding="utf-8") as f: json.dump(report, f, indent=1)
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
