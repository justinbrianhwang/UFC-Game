"""Run the official Gymnasium and PettingZoo API checkers on every ruleset x observation-mode combination.

    python tools/env_checkers.py --out report.json

Checkers: ``gymnasium.utils.env_checker.check_env`` (Gymnasium wrapper, both sides),
``pettingzoo.test.parallel_api_test`` and ``pettingzoo.test.parallel_seed_test`` (PettingZoo parallel
wrapper). Each combination is reported as passed / failed with the exception text; nothing is skipped
silently.
"""
from __future__ import annotations

import argparse
import json
import platform
import time
import traceback
import warnings

import gymnasium
import pettingzoo
from gymnasium.utils.env_checker import check_env
from pettingzoo.test import parallel_api_test, parallel_seed_test

from ufc_env import __version__
from ufc_env.gym_env import UFCGymEnv
from ufc_env.pettingzoo_env import UFCParallelEnv

OPPONENT = {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}}
FIGHTERS = {"legacy": (0, 5), "advanced": (6, 7)}


def run(name, fn):
    t0 = time.perf_counter()
    try:
        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always")
            fn()
        return {"check": name, "status": "passed", "seconds": round(time.perf_counter() - t0, 2),
                "warnings": sorted({str(w.message)[:200] for w in caught})}
    except Exception as exc:  # reported, never hidden
        return {"check": name, "status": "failed", "error": f"{type(exc).__name__}: {exc}",
                "traceback": traceback.format_exc()[-1500:]}


def main(argv=None) -> int:
    p = argparse.ArgumentParser(); p.add_argument("--out", required=True)
    a = p.parse_args(argv)
    results = []
    for ruleset in ("legacy", "advanced"):
        for mode in ("state", "rgb", "multimodal", "semantic"):
            fa, fb = FIGHTERS[ruleset]
            for side in (0, 1):
                def gym(side=side, mode=mode, ruleset=ruleset):
                    env = UFCGymEnv(fa, fb, side=side, ruleset=ruleset, observation_mode=mode, max_steps=300, opponent=OPPONENT)
                    try: check_env(env, skip_render_check=True)
                    finally: env.close()
                results.append(run(f"gymnasium check_env {ruleset} {mode} side {side}", gym))
            results.append(run(f"pettingzoo parallel_api_test {ruleset} {mode}",
                               lambda: parallel_api_test(UFCParallelEnv(fa, fb, ruleset=ruleset, observation_mode=mode,
                                                                        max_steps=300), num_cycles=120)))
            results.append(run(f"pettingzoo parallel_seed_test {ruleset} {mode}",
                               lambda: parallel_seed_test(lambda: UFCParallelEnv(fa, fb, ruleset=ruleset,
                                                                                 observation_mode=mode, max_steps=200))))
            print(*(f"{r['status']:7s} {r['check']}" for r in results[-4:]), sep="\n", flush=True)
    report = {"ufc_env": __version__, "gymnasium": gymnasium.__version__, "pettingzoo": pettingzoo.__version__,
              "python": platform.python_version(), "platform": platform.platform(), "results": results,
              "passed": sum(r["status"] == "passed" for r in results), "failed": sum(r["status"] == "failed" for r in results)}
    with open(a.out, "w", encoding="utf-8") as f: json.dump(report, f, indent=1)
    print(f"{report['passed']} passed, {report['failed']} failed")
    return 0 if report["failed"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
