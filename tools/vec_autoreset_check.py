"""Check automatic resets in Stable-Baselines3 vectorized environments against single-environment replays.

Runs N ``UFCGymEnv`` copies in an SB3 ``SubprocVecEnv`` (spawn) with a fixed action schedule that does not
depend on observations, until every environment has finished at least one episode naturally or by the step
budget (half of the environments get a short budget, so time-limit truncations occur). Every finished episode
is then replayed alone in a fresh ``UFCGymEnv`` from its recorded seed with the same actions, and compared:

* the sequence of rewards (so the automatic reset adds or repeats no reward), length, terminated/truncated;
* SB3's ``info["terminal_observation"]`` against the replay's final observation;
* ``info["TimeLimit.truncated"]`` against the replay's truncation flag;
* the observation returned with the done flag against a fresh ``reset(seed=next episode seed)``;
* episode seeds: recorded, unique across all environments, outside the held-out range 20000..29999.

usage: python tools/vec_autoreset_check.py [--envs 4] [--short 1500] [--long 14000] [--out report.json]
Exit code 0 when every check passes.
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
TEST_SEEDS = range(20000, 30000)


def action_for(env_index: int, t: int) -> np.ndarray:
    """Deterministic schedule (independent of observations): walk in, throw a strike, guard."""
    phase = (t + 7 * env_index) % 40
    if phase < 20: return np.array([2, 0, 0, 2, 0])      # forward + cross
    if phase < 30: return np.array([2, 0, 0, 1, 0])      # forward + jab
    return np.array([1, 0, 1, 0, 0])                     # stand and guard


def make_env(budget: int, difficulty: str):
    def factory():
        from ufc_env.agents import NativeAIAgent
        from ufc_env.gym_env import UFCGymEnv
        from ufc_env.rewards import RewardConfig
        return UFCGymEnv(0, 1, opponent=NativeAIAgent(difficulty), max_steps=budget,
                         reward_config=RewardConfig(damage_dealt=0.01, damage_taken=-0.01))
    return factory


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--envs", type=int, default=4)
    p.add_argument("--short", type=int, default=1500, help="step budget of the odd environments")
    p.add_argument("--long", type=int, default=14000, help="step budget of the even environments")
    p.add_argument("--difficulty", default="Hard")
    p.add_argument("--seed", type=int, default=3000)
    p.add_argument("--max-vec-steps", type=int, default=60000)
    p.add_argument("--min-episodes", type=int, default=2, help="finished episodes per environment")
    p.add_argument("--out", default=None)
    a = p.parse_args(argv)
    from stable_baselines3.common.vec_env import SubprocVecEnv

    budgets = [a.long if i % 2 == 0 else a.short for i in range(a.envs)]
    venv = SubprocVecEnv([make_env(b, a.difficulty) for b in budgets], start_method="spawn")
    venv.seed(a.seed)                                        # env i: reset(seed=a.seed+i), then its own generator
    obs = venv.reset()
    start_obs = [obs[i].copy() for i in range(a.envs)]
    current = [{"t0": 0, "rewards": [], "actions": []} for _ in range(a.envs)]
    episodes, t, started = [], 0, time.perf_counter()
    done_count = [0] * a.envs
    while t < a.max_vec_steps and (min(done_count) < a.min_episodes or not any(e["truncated"] for e in episodes)
                                   or not any(e["terminated"] for e in episodes)):
        actions = np.stack([action_for(i, t - current[i]["t0"]) for i in range(a.envs)])
        obs, rewards, dones, infos = venv.step(actions)
        for i in range(a.envs):
            current[i]["rewards"].append(float(rewards[i])); current[i]["actions"].append(actions[i].tolist())
            if dones[i]:
                info = infos[i]
                truncated = bool(info.get("TimeLimit.truncated", False))
                episodes.append({"env": i, "budget": budgets[i], "seed": int(info["seeds"]["root"]),
                                 "rewards": current[i]["rewards"], "actions": current[i]["actions"],
                                 "terminated": not truncated, "truncated": truncated, "category": info["category"],
                                 "terminal_observation": np.asarray(info["terminal_observation"]).tolist(),
                                 "next_observation": obs[i].tolist()})
                current[i] = {"t0": t + 1, "rewards": [], "actions": []}
                done_count[i] += 1
        t += 1
    wall = time.perf_counter() - started
    venv.close()

    failures, checked, reset_checks = [], [], 0
    seeds = [e["seed"] for e in episodes]
    if len(set(seeds)) != len(seeds): failures.append("duplicate episode seeds across environments")
    if any(s in TEST_SEEDS for s in seeds): failures.append("an episode used a held-out test seed")
    for k, e in enumerate(episodes):
        env = make_env(e["budget"], a.difficulty)()        # same configuration, fresh process-local copy
        o, info = env.reset(seed=e["seed"])
        rewards, term, trunc, last = [], False, False, o
        for act in e["actions"]:
            last, r, term, trunc, info = env.step(np.array(act))
            rewards.append(float(r))
            if term or trunc: break
        env.close()
        problems = []
        if len(rewards) != len(e["rewards"]): problems.append(f"length {len(e['rewards'])} vs replay {len(rewards)}")
        elif not np.array_equal(np.float32(rewards), np.float32(e["rewards"])): problems.append("rewards differ")
        if (term, trunc) != (e["terminated"], e["truncated"]): problems.append(f"flags {(e['terminated'], e['truncated'])} vs {(term, trunc)}")
        if not np.array_equal(np.float32(last), np.float32(e["terminal_observation"])): problems.append("terminal_observation differs")
        nxt = [x for x in episodes[k + 1:] if x["env"] == e["env"]]
        if nxt:                                              # the reset observation that came with the done flag
            fresh = make_env(e["budget"], a.difficulty)()
            o2, _ = fresh.reset(seed=nxt[0]["seed"]); fresh.close(); reset_checks += 1
            if not np.array_equal(np.float32(o2), np.float32(e["next_observation"])): problems.append("reset observation differs")
        checked.append({"env": e["env"], "seed": e["seed"], "steps": len(e["rewards"]), "category": e["category"],
                        "terminated": e["terminated"], "truncated": e["truncated"],
                        "return": float(np.float32(sum(np.float32(e["rewards"])))), "problems": problems})
        failures += [f"env {e['env']} seed {e['seed']}: {x}" for x in problems]
    if not any(e["truncated"] for e in episodes): failures.append("no time-limit truncation occurred")
    if not any(e["terminated"] for e in episodes): failures.append("no natural episode end occurred")
    if min(done_count) < a.min_episodes: failures.append("an environment finished too few episodes")
    if reset_checks < a.envs: failures.append("too few reset observations compared")
    report = {"envs": a.envs, "budgets": budgets, "difficulty": a.difficulty, "vec_steps": t, "wall_seconds": round(wall, 1),
              "episodes": checked, "natural": sum(e["terminated"] for e in episodes),
              "truncated": sum(e["truncated"] for e in episodes), "reset_observations_compared": reset_checks, "failures": failures, "passed": not failures}
    text = json.dumps(report, indent=2)
    if a.out: Path(a.out).write_text(text, encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k != "episodes"}, indent=2))
    for c in checked:
        print(f"  env {c['env']} seed {c['seed']}: {c['steps']} steps, {c['category']}, return {c['return']:.4f}"
              f"{'' if not c['problems'] else '  PROBLEMS: ' + '; '.join(c['problems'])}")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
