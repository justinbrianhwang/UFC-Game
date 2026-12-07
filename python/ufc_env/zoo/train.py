"""Bounded end-to-end training for every model-zoo family (docs/MODEL_ZOO.md).

    ufc-zoo train --family ppo_lstm --out runs/zoo/ppo_lstm --timesteps 4096 [--ruleset advanced] [--seed 0]
    ufc-zoo smoke --out runs/zoo_smoke [--timesteps 2048]        # every family, small budgets

Each run: builds the model and environment, trains with explicit training-partition episode seeds
(0..9999), records evidence that parameters changed and the optimiser's losses, saves the checkpoint with a
versioned manifest, reloads it and checks predictions, then plays real evaluation matches (held-out seeds
20000..) through the ordinary agent interface. These runs prove the infrastructure works; they are smoke
budgets, not trained competitors.
"""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
import hashlib
import importlib.metadata
import json
from pathlib import Path
import platform
import sys
import time
from typing import Any

import numpy as np

from .. import _core
from ..agents import load_agent
from ..core import MatchSession
from ..gym_env import UFCGymEnv
from ..rewards import reward_from_dict
from ..schema import ACTION_NVECS, ACTION_NVECS_V2, schema_for_ruleset
from ..visual import VisualConfig
from . import catalogue

FAMILIES = ("dqn", "ppo_mlp", "ppo_lstm", "ppo_transformer", "bc", "cnn_ppo", "vit_ppo", "multimodal_ppo")
MODES = {"cnn_ppo": "rgb", "vit_ppo": "rgb", "multimodal_ppo": "multimodal"}
TRAIN_SEEDS = (0, 9999)
EVAL_SEEDS = (20000, 20001)


@dataclass
class TrainSpec:
    family: str
    out: str
    timesteps: int = 4096
    seed: int = 0
    ruleset: str = "advanced"
    fighter_a: int = 7
    fighter_b: int = 1
    side: int = 0
    opponent: dict = field(default_factory=lambda: {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}})
    n_envs: int = 1
    max_steps: int = 3000
    device: str = "cpu"
    image_size: int = 84
    history: int = 8
    reward: dict | None = None
    eval_seeds: tuple = EVAL_SEEDS
    eval_max_steps: int = 3000
    bc_episodes: int = 4
    bc_epochs: int = 8

    def validate(self) -> None:
        if self.family not in FAMILIES: raise ValueError(f"family must be one of {FAMILIES}")
        if not 64 <= self.timesteps <= 10_000_000: raise ValueError("timesteps must be 64..10,000,000")
        if not 1 <= self.n_envs <= 16: raise ValueError("n_envs must be 1..16 (bounded; never all cores by default)")
        schema_for_ruleset(self.ruleset)


class TrainingSeeds:
    """Episode seeds for one training environment: explicit, inside the training partition, recorded."""
    def __init__(self, seed: int):
        self.rng = np.random.default_rng([seed, 0x5EED])
        self.used: list[int] = []

    def next(self) -> int:
        s = int(self.rng.integers(TRAIN_SEEDS[0], TRAIN_SEEDS[1] + 1)); self.used.append(s)
        return s


def _make_env(spec: TrainSpec, rank: int, seeds_out: list):
    import gymnasium as gym
    from stable_baselines3.common.monitor import Monitor
    from .wrappers import CatalogueWrapper, HistoryWrapper
    schema = schema_for_ruleset(spec.ruleset)
    mode = MODES.get(spec.family, "state")

    class SeededReset(gym.Wrapper):
        def __init__(self, env, seeds: TrainingSeeds):
            super().__init__(env); self.seeds = seeds
        def reset(self, *, seed=None, options=None):
            return self.env.reset(seed=self.seeds.next(), options=options)

    def thunk():
        visual = VisualConfig(width=spec.image_size, height=spec.image_size) if mode != "state" else None
        env = UFCGymEnv(spec.fighter_a, spec.fighter_b, side=spec.side, opponent=dict(spec.opponent), max_steps=spec.max_steps,
                        reward_config=reward_from_dict(spec.reward, spec.ruleset), ruleset=spec.ruleset,
                        observation_mode=mode, visual_config=visual)
        seeds = TrainingSeeds(spec.seed * 1000 + rank); seeds_out.append(seeds)
        env = SeededReset(env, seeds)
        if spec.family == "dqn": env = CatalogueWrapper(env, schema)
        if spec.family == "ppo_transformer": env = HistoryWrapper(env, spec.history)
        return Monitor(env)
    return thunk


def _build_model(spec: TrainSpec, env):
    from stable_baselines3 import DQN, PPO
    common = dict(seed=spec.seed, device=spec.device, verbose=0)
    ppo = dict(n_steps=max(64, 256 // spec.n_envs), batch_size=64, n_epochs=4, learning_rate=3e-4, **common)
    f = spec.family
    if f == "dqn":
        return DQN("MlpPolicy", env, learning_starts=256, buffer_size=20000, train_freq=4, gradient_steps=1,
                   target_update_interval=500, exploration_fraction=0.3, batch_size=64, **common)
    if f == "ppo_mlp": return PPO("MlpPolicy", env, **ppo)
    if f == "ppo_lstm":
        from sb3_contrib import RecurrentPPO
        return RecurrentPPO("MlpLstmPolicy", env, **{**ppo, "batch_size": 64})
    if f == "ppo_transformer":
        from .networks import HistoryTransformerExtractor
        return PPO("MlpPolicy", env, policy_kwargs={"features_extractor_class": HistoryTransformerExtractor,
                                                    "features_extractor_kwargs": {"d_model": 64, "heads": 4, "layers": 2}}, **ppo)
    if f == "cnn_ppo": return PPO("CnnPolicy", env, **{**ppo, "n_steps": max(64, 128 // spec.n_envs)})
    if f == "vit_ppo":
        from .networks import ViTExtractor
        patch = 12 if spec.image_size % 12 == 0 else 8
        return PPO("CnnPolicy", env, policy_kwargs={"features_extractor_class": ViTExtractor,
                                                    "features_extractor_kwargs": {"patch": patch, "d_model": 64, "heads": 4, "layers": 2}},
                   **{**ppo, "n_steps": max(64, 128 // spec.n_envs)})
    if f == "multimodal_ppo": return PPO("MultiInputPolicy", env, **{**ppo, "n_steps": max(64, 128 // spec.n_envs)})
    raise ValueError(f)


def _versions() -> dict:
    def v(name):
        try: return importlib.metadata.version(name)
        except importlib.metadata.PackageNotFoundError: return None
    return {"python": platform.python_version(), "ufc_env": v("ufc-env"), "torch": v("torch"), "stable_baselines3": v("stable-baselines3"),
            "sb3_contrib": v("sb3-contrib"), "gymnasium": v("gymnasium"), "numpy": np.__version__}


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _evaluate(spec: TrainSpec, checkpoint: Path, mode: str, visual: VisualConfig | None) -> list[dict]:
    """Real matches through the ordinary agent interface, held-out seeds, both categories recorded."""
    rows = []
    for seed in spec.eval_seeds:
        agent = load_agent({"class": "ufc_env.zoo.policy:ZooPolicyAgent", "checkpoint": str(checkpoint)})
        opponent = load_agent(dict(spec.opponent))
        agents = [None, None]; agents[spec.side] = agent; agents[1 - spec.side] = opponent
        s = MatchSession(spec.fighter_a, spec.fighter_b, agents=tuple(agents), max_steps=spec.eval_max_steps,
                         ruleset=spec.ruleset, observation_mode=mode, visual_config=visual)
        s.reset(seed)
        start = time.perf_counter()
        while s.category == "running": s.step()
        rows.append({"seed": seed, "category": s.category, "steps": s.steps, "result": s.native.result(),
                     "wall_seconds": time.perf_counter() - start,
                     "policy_latency_ms_mean": 1000 * float(np.mean(s.latencies[spec.side])) if s.latencies[spec.side] else None})
        s.close()
    return rows


def train(spec: TrainSpec) -> dict:
    spec.validate()
    import torch
    out = Path(spec.out)
    if (out / "model.manifest.json").exists(): raise FileExistsError("Use a fresh output directory")
    out.mkdir(parents=True, exist_ok=True)
    schema = schema_for_ruleset(spec.ruleset)
    mode = MODES.get(spec.family, "state")
    visual = VisualConfig(width=spec.image_size, height=spec.image_size) if mode != "state" else None
    torch.manual_seed(spec.seed)
    started = time.perf_counter()
    if spec.family == "bc":
        from .bc import train_bc
        report = train_bc(spec, out)
        checkpoint = out / "model.pt"
    else:
        from stable_baselines3.common.callbacks import BaseCallback
        from stable_baselines3.common.vec_env import DummyVecEnv
        seeds: list[TrainingSeeds] = []
        env = DummyVecEnv([_make_env(spec, r, seeds) for r in range(spec.n_envs)])
        model = _build_model(spec, env)
        before = torch.nn.utils.parameters_to_vector(model.policy.parameters()).detach().clone()
        losses: list[dict] = []

        class Losses(BaseCallback):
            def _on_step(self) -> bool: return True
            def _on_rollout_end(self) -> None:
                vals = {k: float(v) for k, v in self.model.logger.name_to_value.items() if k.startswith("train/")}
                if vals: losses.append(vals)
        model.learn(total_timesteps=spec.timesteps, callback=Losses(), progress_bar=False)
        vals = {k: float(v) for k, v in model.logger.name_to_value.items() if k.startswith("train/")}
        if vals: losses.append(vals)
        after = torch.nn.utils.parameters_to_vector(model.policy.parameters()).detach()
        checkpoint = out / "model.zip"
        model.save(checkpoint)
        # reload and compare deterministic predictions on stored observations
        probe_env = DummyVecEnv([_make_env(spec, 99, [])])
        obs = probe_env.reset(); batch = []
        for _ in range(16):
            batch.append(obs)
            obs, *_ = probe_env.step(np.array([probe_env.action_space.sample()]))
        from .policy import load_model
        reloaded = load_model(spec.family, checkpoint, spec.device)
        same = True
        for o in batch:
            a, _ = model.predict(o, deterministic=True, episode_start=np.array([True]))
            b, _ = reloaded.predict(o, deterministic=True, episode_start=np.array([True]))
            same &= bool(np.array_equal(a, b))
        updates = getattr(model, "_n_updates", None)
        report = {"actual_timesteps": int(model.num_timesteps), "optimizer_updates": int(updates) if updates is not None else None,
                  "parameter_change_l2": float(torch.linalg.vector_norm(after - before)), "losses": losses[-5:],
                  "loss_records": len(losses), "reload_predictions_equal": same,
                  "training_episode_seeds": [s.used for s in seeds],
                  "parameters": {"total": int(sum(p.numel() for p in model.policy.parameters())),
                                 "trainable": int(sum(p.numel() for p in model.policy.parameters() if p.requires_grad))},
                  "architecture": str(model.policy).splitlines()[0] + " ...",
                  "hyperparameters": {k: v for k, v in {"n_steps": getattr(model, "n_steps", None), "batch_size": getattr(model, "batch_size", None),
                                      "n_epochs": getattr(model, "n_epochs", None), "learning_rate": float(model.learning_rate) if not callable(model.learning_rate) else "schedule",
                                      "gamma": getattr(model, "gamma", None)}.items() if v is not None}}
        env.close(); probe_env.close()
    manifest = {
        "family": spec.family, "algorithm": {"dqn": "DQN (SB3)", "ppo_lstm": "RecurrentPPO (sb3-contrib)", "bc": "behaviour cloning (PyTorch)"}.get(spec.family, "PPO (SB3)"),
        "model_version": 1, "ruleset": spec.ruleset, "observation_mode": mode, "observation_schema": schema,
        "observation_dim": 164 if schema == 2 else 109, "action_schema": schema,
        "action_catalogue": catalogue.spec(schema) if spec.family == "dqn" else None,
        "mask_semantics": "not consumed (the policy does not read the action mask)",
        "visual": visual.spec() if visual else None, "history_window": spec.history if spec.family == "ppo_transformer" else None,
        "history_supply": "explicit stacked observations (HistoryWrapper / HistoryBuffer)" if spec.family == "ppo_transformer" else None,
        "reward_config": reward_from_dict(spec.reward, spec.ruleset).to_dict(),
        "information_access": "public_observation", "training_seed": spec.seed, "requested_timesteps": spec.timesteps,
        "n_envs": spec.n_envs, "training_opponents": [spec.opponent], "fighters": [spec.fighter_a, spec.fighter_b], "side": spec.side,
        "seed_partitions": {"train": list(TRAIN_SEEDS), "test": [20000, 29999]},
        "checkpoint_sha256": _sha256(checkpoint), "checkpoint_bytes": checkpoint.stat().st_size,
        "device": spec.device, "versions": _versions(), "engine_version": _core.ENGINE_VERSION,
        "created": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "status": "smoke example (bounded training; not a competitive model)",
        "parameters": report.get("parameters"), "architecture": report.get("architecture"),
        # SB3PolicyAgent compatibility keys (PPO families)
        "observation_schema_version": schema, "action_schema_version": schema,
    }
    (out / "model.manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    report["training_wall_seconds"] = time.perf_counter() - started
    report["evaluation"] = _evaluate(spec, checkpoint, mode, visual)
    report["spec"] = {k: v for k, v in asdict(spec).items() if k != "out"}
    report["platform"] = {"os": platform.platform(), "cpu": platform.processor(), "device": spec.device}
    (out / "training_report.json").write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
    return report


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="ufc-zoo", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("train"); t.add_argument("--family", required=True, choices=FAMILIES)
    s = sub.add_parser("smoke"); s.add_argument("--families", nargs="*", default=list(FAMILIES))
    for p in (t, s):
        p.add_argument("--out", required=True); p.add_argument("--timesteps", type=int, default=2048)
        p.add_argument("--seed", type=int, default=0); p.add_argument("--ruleset", default="advanced", choices=("legacy", "advanced"))
        p.add_argument("--device", default="cpu"); p.add_argument("--n-envs", type=int, default=1)
    a = ap.parse_args(argv)
    families = [a.family] if a.cmd == "train" else a.families
    summary = {}
    for fam in families:
        out = Path(a.out) / fam if a.cmd == "smoke" else Path(a.out)
        r = train(TrainSpec(family=fam, out=str(out), timesteps=a.timesteps, seed=a.seed, ruleset=a.ruleset, device=a.device, n_envs=a.n_envs))
        summary[fam] = {k: r.get(k) for k in ("actual_timesteps", "optimizer_updates", "parameter_change_l2", "reload_predictions_equal",
                                              "training_wall_seconds")} | {"evaluation": [e["category"] for e in r["evaluation"]]}
        print(fam, json.dumps(summary[fam]), flush=True)
    if a.cmd == "smoke": (Path(a.out) / "zoo_smoke_summary.json").write_text(json.dumps(summary, indent=1), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
