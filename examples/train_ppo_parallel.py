"""Vectorized PPO (Stable-Baselines3) on N independent UFCGymEnv copies, then save, reload and evaluate.

    python examples/train_ppo_parallel.py --envs 4 --device cpu --timesteps 10000 --out runs/ppo_parallel

* ``--vec subproc`` (default) runs each environment in its own spawn-started process (portable,
  also on Windows); ``--vec dummy`` steps them in this process.
* Seeding: environment i is reset first with seed ``seed * 1000 + i`` and from then on draws its
  episode seeds from its own generator (``UFCGymEnv.reset()`` without a seed, fixed in 2.2.1), so the
  N episode streams are independent and the whole run is reproducible for the same --seed, --envs and
  library versions. The used episode seeds are recorded; none may fall into the held-out test range
  20000..29999 used for evaluation (checked, the run fails otherwise).
* Terminal and truncated transitions: SB3's VecEnv keeps the final observation of an episode in
  ``info["terminal_observation"]`` and marks budget truncation with ``TimeLimit.truncated``; PPO
  bootstraps truncated episodes. The automatic reset itself carries no reward.
* ``--device cpu|cuda|cuda:N`` places the policy; a CUDA request without CUDA is an error. The
  environments always run on the CPU (the simulation is C++).

This is an infrastructure example: a short run checks the pipeline, it is not a tuned agent.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import time

import gymnasium as gym
import numpy as np

from ufc_env import _core
from ufc_env.agents import SB3PolicyAgent, load_agent
from ufc_env.core import MatchSession
from ufc_env.devices import resolve_device, runtime_info
from ufc_env.evaluation import _write_json, run_evaluation
from ufc_env.gym_env import UFCGymEnv
from ufc_env.rewards import RewardConfig
from ufc_env.schema import ACTION_SCHEMA_VERSION, OBSERVATION_SCHEMA_VERSION, SDK_VERSION

TEST_SEEDS = range(20000, 30000)


class EpisodeLog(gym.Wrapper):
    """Records the episode seeds this environment actually played and its completed episodes."""

    def __init__(self, env):
        super().__init__(env)
        self.seeds, self.completed = [], []

    def reset(self, **kwargs):
        obs, info = self.env.reset(**kwargs)
        self.seeds.append(int(info["seeds"]["root"]))
        return obs, info

    def step(self, action):
        obs, reward, terminated, truncated, info = self.env.step(action)
        if terminated or truncated:
            self.completed.append({"category": info["category"], "winner": info["result"]["winner"],
                                   "steps": info["steps"], "seed": int(info["seeds"]["root"])})
        return obs, reward, terminated, truncated, info

    def log(self):
        return {"seeds": list(self.seeds), "completed": list(self.completed)}


def make_env(fighter_a, fighter_b, side, opponent, max_steps, reward):
    def factory():
        return EpisodeLog(UFCGymEnv(fighter_a, fighter_b, side=side, opponent=load_agent(opponent),
                                    max_steps=max_steps, reward_config=RewardConfig(**reward)))
    return factory


def train(*, out, envs=4, timesteps=10000, seed=0, device="cpu", vec="subproc", fighter_a=0, fighter_b=1, side=0,
          opponent=None, reward=None, max_steps=14000, n_steps=256, evaluation_seeds=(20000, 20001), workers=1) -> dict:
    import torch
    from stable_baselines3 import PPO
    from stable_baselines3.common.vec_env import DummyVecEnv, SubprocVecEnv
    if envs < 1: raise ValueError("--envs must be >= 1")
    if not 0 <= seed < 10: raise ValueError("--seed must be 0..9 (environment seeds seed*1000+i stay below 10000)")
    if any(s not in TEST_SEEDS for s in evaluation_seeds): raise ValueError("evaluation seeds must be in 20000..29999")
    device = resolve_device(device)
    out = Path(out).resolve(); out.mkdir(parents=True, exist_ok=True)
    if (out / "model.zip").exists(): raise FileExistsError("Use a fresh output directory")
    opponent = opponent or {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}}
    reward = reward or RewardConfig(damage_dealt=0.01, damage_taken=-0.01).to_dict()
    torch.set_num_threads(1)
    factories = [make_env(fighter_a, fighter_b, side, opponent, max_steps, reward) for _ in range(envs)]
    venv = SubprocVecEnv(factories, start_method="spawn") if vec == "subproc" else DummyVecEnv(factories)
    venv.seed(seed * 1000)               # env i: reset(seed=seed*1000+i), then its own generator
    model = PPO("MlpPolicy", venv, n_steps=n_steps, batch_size=min(256, n_steps * envs), n_epochs=4,
                learning_rate=3e-4, seed=seed, device=device, verbose=0)
    if str(model.device) != device: raise RuntimeError(f"PPO placed on {model.device}, requested {device}")
    start = time.perf_counter()
    model.learn(total_timesteps=timesteps)
    wall = time.perf_counter() - start
    logs = venv.env_method("log")
    venv.close()
    used = [s for log in logs for s in log["seeds"]]
    if any(s in TEST_SEEDS for s in used): raise RuntimeError("A training episode used a held-out test seed")
    completed = [c for log in logs for c in log["completed"]]
    model_path = out / "model.zip"; model.save(model_path)
    manifest = {"sdk_version": SDK_VERSION, "engine_version": _core.ENGINE_VERSION, "build_id": _core.build_id(),
                "observation_schema_version": OBSERVATION_SCHEMA_VERSION, "action_schema_version": ACTION_SCHEMA_VERSION,
                "reward_config": reward, "algorithm": "PPO", "policy": "MlpPolicy", "device": str(model.device),
                "runtime": runtime_info(str(model.device)), "n_envs": envs, "vec_env": vec,
                "requested_timesteps": timesteps, "actual_timesteps": int(model.num_timesteps), "training_wall_seconds": wall,
                "env_steps_per_second": model.num_timesteps / wall if wall else None,
                "training_seed": seed, "env_seed_base": seed * 1000,
                "episode_seeds_per_env": [log["seeds"] for log in logs],
                "training_completed_episodes": len(completed),
                "training_categories": dict(Counter(c["category"] for c in completed)),
                "evaluation_seeds": list(evaluation_seeds), "opponent": opponent, "fighters": [fighter_a, fighter_b],
                "side": side, "hyperparameters": {"n_steps": n_steps, "batch_size": min(256, n_steps * envs),
                                                  "n_epochs": 4, "learning_rate": 3e-4}}
    _write_json(model_path.with_suffix(".manifest.json"), manifest)
    # reload exactly as an evaluation would and compare a deterministic prediction
    reloaded = SB3PolicyAgent(str(model_path), device=device)
    probe = MatchSession(fighter_a, fighter_b); observation = probe.reset(evaluation_seeds[0])[side]
    reloaded.reset(evaluation_seeds[0], {})
    if not np.array_equal(model.predict(observation.vector, deterministic=True)[0], reloaded.act(observation)):
        raise RuntimeError("Reloaded policy predicts differently")
    reloaded.close(); probe.close()
    assigned = (fighter_a, fighter_b) if side == 0 else (fighter_b, fighter_a)
    config = {"agents": {"ppo": {"class": "ufc_env.agents:SB3PolicyAgent", "checkpoint": str(model_path),
                                 "kwargs": {"device": device}}, "opponent": opponent},
              "matchups": [{"agent_a": "ppo", "agent_b": "opponent", "fighters_a": [assigned[0]], "fighters_b": [assigned[1]]}],
              "seeds": list(evaluation_seeds), "side_swap": True, "rounds": 3, "max_steps": max_steps,
              "record_traces": "all", "reward": reward}
    evaluation = run_evaluation(config, out / "evaluation", workers=workers)
    manifest.update(reload_verified=True, evaluation_status=evaluation["status"], evaluation_matches=evaluation["completed_matches"])
    _write_json(out / "training_report.json", manifest)
    return manifest


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--envs", type=int, default=4); p.add_argument("--timesteps", type=int, default=10000)
    p.add_argument("--device", default="cpu"); p.add_argument("--vec", choices=("subproc", "dummy"), default="subproc")
    p.add_argument("--seed", type=int, default=0); p.add_argument("--out", default="runs/ppo_parallel")
    p.add_argument("--n-steps", type=int, default=256, help="rollout steps per environment")
    p.add_argument("--max-steps", type=int, default=14000); p.add_argument("--eval-seeds", default="20000,20001")
    p.add_argument("--eval-workers", type=int, default=1)
    a = p.parse_args(argv)
    r = train(out=a.out, envs=a.envs, timesteps=a.timesteps, seed=a.seed, device=a.device, vec=a.vec, n_steps=a.n_steps,
              max_steps=a.max_steps, evaluation_seeds=tuple(map(int, a.eval_seeds.split(","))), workers=a.eval_workers)
    print(json.dumps({k: r[k] for k in ("actual_timesteps", "training_wall_seconds", "env_steps_per_second", "n_envs",
                                        "device", "training_categories", "evaluation_status", "evaluation_matches")}))
    return 0 if r["evaluation_status"] == "complete" else 1


if __name__ == "__main__":
    raise SystemExit(main())
