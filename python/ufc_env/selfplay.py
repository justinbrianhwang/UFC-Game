"""Self-play with frozen historical opponents and a bounded local population (docs/SELF_PLAY.md).

    ufc-selfplay train --out runs/selfplay --timesteps 8192 [--refresh 2048] [--pool-size 6] [--sampling uniform|recent|pfsp]

One trainable learner (PPO, state observations) plays frozen opponents drawn per episode from a population of
historical learner snapshots plus fixed baselines. Opponents are loaded from immutable checkpoint copies inside
the population folder (content SHA-256 checked before and after training) and never receive gradient updates.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import hashlib
import json
from pathlib import Path
import shutil
import sys
import time
from typing import Any

import numpy as np

from .agents import NoopAgent, load_agent

SAMPLING = ("uniform", "recent", "pfsp")


def sha256(path: Path) -> str:
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class PolicyPopulation:
    """Members are agent specs; learner snapshots are copied into ``root`` and identified by content hash.

    ``max_snapshots`` bounds the number of snapshots kept (the oldest unpinned snapshot is dropped from the
    population and its copy inside ``root`` is deleted; files outside ``root`` are never touched). Baselines
    (fixed specs) are always kept. Sampling: ``uniform`` over all members, ``recent`` (weight 2^rank, newer
    snapshots more likely), ``pfsp`` (prioritised fictitious self-play: weight (1 - p)^2 where p is the
    learner's observed win rate against the member, with a Beta(1, 1) prior).
    """
    def __init__(self, root: str | Path, max_snapshots: int = 6, sampling: str = "uniform", seed: int = 0):
        if sampling not in SAMPLING: raise ValueError(f"sampling must be one of {SAMPLING}")
        if not 1 <= max_snapshots <= 64: raise ValueError("max_snapshots must be 1..64")
        self.root = Path(root); self.root.mkdir(parents=True, exist_ok=True)
        self.max_snapshots, self.sampling = max_snapshots, sampling
        self.rng = np.random.default_rng([seed, 0x5E1F])
        self.members: list[dict] = []
        self.results: dict[str, list[int]] = {}         # member id -> [learner wins, natural bouts]
        self.removed: list[dict] = []

    def add_baseline(self, name: str, spec: dict) -> dict:
        m = {"id": f"baseline:{name}", "kind": "baseline", "spec": spec, "pinned": True}
        self.members.append(m); return m

    def add_snapshot(self, checkpoint: Path, step: int) -> dict:
        digest = sha256(checkpoint)
        dest = self.root / f"snapshot_{step:09d}_{digest[:12]}"
        dest.mkdir(exist_ok=False)
        shutil.copy2(checkpoint, dest / "model.zip")
        shutil.copy2(checkpoint.with_suffix(".manifest.json"), dest / "model.manifest.json")
        m = {"id": f"snapshot:{digest[:16]}", "kind": "snapshot", "step": step, "sha256": digest,
             "spec": {"class": "ufc_env.zoo.policy:ZooPolicyAgent", "checkpoint": str(dest / "model.zip")}, "pinned": False}
        self.members.append(m)
        snapshots = [x for x in self.members if x["kind"] == "snapshot" and not x["pinned"]]
        while len(snapshots) > self.max_snapshots:
            old = snapshots.pop(0); self.members.remove(old); self.removed.append(old)
            shutil.rmtree(Path(old["spec"]["checkpoint"]).parent)    # only our own copy inside root
        return m

    def weights(self) -> np.ndarray:
        n = len(self.members)
        if self.sampling == "uniform": w = np.ones(n)
        elif self.sampling == "recent": w = np.array([2.0 ** i for i in range(n)])
        else:
            w = []
            for m in self.members:
                wins, bouts = self.results.get(m["id"], [0, 0])
                p = (wins + 1) / (bouts + 2)
                w.append((1 - p) ** 2)
            w = np.asarray(w)
        return w / w.sum()

    def sample(self) -> dict:
        return self.members[int(self.rng.choice(len(self.members), p=self.weights()))]

    def record(self, member_id: str, learner_won: bool | None) -> None:
        r = self.results.setdefault(member_id, [0, 0])
        if learner_won is not None: r[0] += int(learner_won); r[1] += 1

    def state(self) -> dict:
        return {"sampling": self.sampling, "max_snapshots": self.max_snapshots,
                "members": [{k: v for k, v in m.items() if k != "spec"} | {"checkpoint": m["spec"].get("checkpoint")} for m in self.members],
                "removed": [m["id"] for m in self.removed], "results": self.results}


class PoolOpponentAgent(NoopAgent):
    """Frozen opponent chosen at every episode start from the population (opponent weights fixed per episode)."""
    privileged = False

    def __init__(self, population: PolicyPopulation, log: list | None = None):
        self.population, self.log = population, log if log is not None else []
        self.cache: dict[str, Any] = {}
        self.current = None; self.member = None
        self.previous_member = None   # the member of the episode that just ended (vector envs reset immediately)

    def bind_env(self, env, side, fighter):           # forwarded to privileged baselines (native AI)
        self._bound = (env, side, fighter)

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        self.previous_member = self.member
        self.member = self.population.sample()
        mid = self.member["id"]
        if mid not in self.cache: self.cache[mid] = load_agent(dict(self.member["spec"]))
        self.current = self.cache[mid]
        if getattr(self.current, "privileged", False):
            if not hasattr(self, "_bound"): raise RuntimeError("privileged baseline needs bind_env")
            self.current.bind_env(*self._bound)
        self.current.reset(seed, metadata)
        self.log.append({"opponent": mid, "seed": int(seed), "side": metadata.get("side"), "fighters": list(metadata.get("fighters", []))})

    @property
    def privileged_member(self) -> bool:
        return bool(self.member and self.member["kind"] == "baseline" and "NativeAIAgent" in self.member["spec"]["class"])

    def act(self, observation):
        return self.current.act(observation)

    def close(self) -> None:
        for a in self.cache.values():
            try: a.close()
            except Exception: pass


@dataclass
class SelfPlaySpec:
    out: str
    timesteps: int = 8192
    refresh: int = 2048
    pool_size: int = 4
    sampling: str = "uniform"
    seed: int = 0
    ruleset: str = "advanced"
    matchups: list = field(default_factory=lambda: [(7, 1, 0), (1, 7, 1)])     # (fighter_a, fighter_b, learner side)
    max_steps: int = 3000
    baselines: dict = field(default_factory=lambda: {"rule-based": {"class": "ufc_env.zoo.baselines:RuleBasedAgent"}})
    held_out: dict = field(default_factory=lambda: {"native-easy": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}},
                                                    "public-adaptive": {"class": "ufc_env.zoo.baselines:PublicAdaptiveAgent"}})
    eval_seeds: tuple = (20000, 20001)
    league_max_steps: int = 12000


def train_selfplay(spec: SelfPlaySpec) -> dict:
    import torch
    from stable_baselines3 import PPO
    from stable_baselines3.common.callbacks import BaseCallback
    from stable_baselines3.common.monitor import Monitor
    from stable_baselines3.common.vec_env import DummyVecEnv
    from .gym_env import UFCGymEnv
    from .rewards import reward_from_dict
    from .schema import schema_for_ruleset
    from .zoo.train import TrainingSeeds, _versions
    out = Path(spec.out)
    if (out / "selfplay_report.json").exists(): raise FileExistsError("Use a fresh output directory")
    out.mkdir(parents=True, exist_ok=True)
    schema = schema_for_ruleset(spec.ruleset)
    pop = PolicyPopulation(out / "population", spec.pool_size, spec.sampling, spec.seed)
    for name, s in spec.baselines.items(): pop.add_baseline(name, s)
    episode_log: list = []
    opponents = []

    def make(i, fa, fb, side):
        def thunk():
            import gymnasium as gym
            opp = PoolOpponentAgent(pop, episode_log); opponents.append(opp)
            env = UFCGymEnv(fa, fb, side=side, opponent=opp, max_steps=spec.max_steps, ruleset=spec.ruleset,
                            reward_config=reward_from_dict(None, spec.ruleset))
            seeds = TrainingSeeds(spec.seed * 1000 + i)
            class Seeded(gym.Wrapper):
                def reset(self, *, seed=None, options=None): return self.env.reset(seed=seeds.next(), options=options)
            return Monitor(Seeded(env))
        return thunk
    env = DummyVecEnv([make(i, *m) for i, m in enumerate(spec.matchups)])
    model = PPO("MlpPolicy", env, n_steps=256, batch_size=64, n_epochs=4, seed=spec.seed, device="cpu", verbose=0)
    snapshots = []

    def snapshot(step):
        d = out / "learner_snapshots" / f"step_{step:09d}"; d.mkdir(parents=True, exist_ok=False)
        path = d / "model.zip"; model.save(path)
        manifest = {"family": "selfplay_ppo", "algorithm": "PPO (SB3) self-play", "ruleset": spec.ruleset, "observation_mode": "state",
                    "observation_schema": schema, "observation_dim": 164 if schema == 2 else 109, "action_schema": schema,
                    "action_catalogue": None, "visual": None, "history_window": None, "information_access": "public_observation",
                    "observation_schema_version": schema, "action_schema_version": schema, "training_step": step,
                    "checkpoint_sha256": sha256(path), "versions": _versions(), "status": "self-play snapshot (bounded smoke)"}
        path.with_suffix(".manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
        m = pop.add_snapshot(path, step); snapshots.append(m["id"]); return m

    snapshot(0)                                             # bootstrap: the randomly initialised learner
    opponent_hashes_before = {m["id"]: m["sha256"] for m in pop.members if m["kind"] == "snapshot"}

    class Refresh(BaseCallback):
        def __init__(self): super().__init__(); self.next = spec.refresh
        def _on_step(self) -> bool:
            for i, (done, info, opp) in enumerate(zip(self.locals["dones"], self.locals["infos"], opponents)):
                if done and opp.previous_member is not None:
                    learner_side = spec.matchups[i][2]
                    natural = info.get("category") == "natural"
                    pop.record(opp.previous_member["id"], (info["result"]["winner"] == learner_side) if natural else None)
            if self.num_timesteps >= self.next:
                snapshot(self.num_timesteps); self.next += spec.refresh
            return True
    before = torch.nn.utils.parameters_to_vector(model.policy.parameters()).detach().clone()
    started = time.perf_counter()
    model.learn(total_timesteps=spec.timesteps, callback=Refresh(), progress_bar=False)
    wall = time.perf_counter() - started
    after = torch.nn.utils.parameters_to_vector(model.policy.parameters()).detach()
    last = pop.members[-1]
    final = last if last["kind"] == "snapshot" and last.get("step") == int(model.num_timesteps) else snapshot(int(model.num_timesteps))
    # frozen opponents never changed: the copies still match the hash recorded when they were added
    immutable = {mid: sha256(Path(m["spec"]["checkpoint"])) == m["sha256"] for m in pop.members if m["kind"] == "snapshot"
                 for mid in [m["id"]]}
    unchanged_before = {mid: (mid not in [m["id"] for m in pop.members]) or
                        sha256(Path(next(m for m in pop.members if m["id"] == mid)["spec"]["checkpoint"])) == h
                        for mid, h in opponent_hashes_before.items()}
    sampled = sorted({e["opponent"] for e in episode_log})
    env.close()
    for o in opponents: o.close()
    # held-out frozen evaluation and a small league
    from .league import run_league
    final_spec = {"class": "ufc_env.zoo.policy:ZooPolicyAgent", "checkpoint": final["spec"]["checkpoint"]}
    first_spec = {"class": "ufc_env.zoo.policy:ZooPolicyAgent", "checkpoint": next(m for m in pop.members if m["kind"] == "snapshot")["spec"]["checkpoint"]}
    league = run_league({"participants": {"learner_final": final_spec, "learner_oldest_kept": first_spec, **spec.held_out},
                         "ruleset": spec.ruleset, "seeds": list(spec.eval_seeds), "max_steps": spec.league_max_steps,
                         "fighters_a": [7], "fighters_b": [1]}, out / "league", workers=1)
    report = {"timesteps": int(model.num_timesteps), "training_wall_seconds": wall,
              "parameter_change_l2": float(torch.linalg.vector_norm(after - before)),
              "snapshots_created": snapshots, "population": pop.state(), "opponents_sampled": sampled,
              "episodes": len(episode_log), "episode_log_head": episode_log[:20],
              "opponent_checkpoints_unchanged": all(immutable.values()) and all(unchanged_before.values()),
              "matchups": spec.matchups, "refresh_rule": "snapshot every `refresh` learner steps; takes effect at each "
                                                       "environment's next episode start",
              "held_out_opponents": list(spec.held_out),
              "league": {k: league.get(k) for k in ("ranking", "natural_bouts", "standings", "elo", "cycles", "head_to_head")},
              "note": "bounded smoke run: proves the self-play machinery; says nothing about solving opponent specialisation"}
    (out / "selfplay_report.json").write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
    return report


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="ufc-selfplay", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("train"); t.add_argument("--out", required=True); t.add_argument("--timesteps", type=int, default=8192)
    t.add_argument("--refresh", type=int, default=2048); t.add_argument("--pool-size", type=int, default=4)
    t.add_argument("--sampling", default="uniform", choices=SAMPLING); t.add_argument("--seed", type=int, default=0)
    t.add_argument("--max-steps", type=int, default=3000, help="episode budget (shorter episodes = more opponent draws)")
    a = ap.parse_args(argv)
    r = train_selfplay(SelfPlaySpec(out=a.out, timesteps=a.timesteps, refresh=a.refresh, pool_size=a.pool_size, sampling=a.sampling,
                                    seed=a.seed, max_steps=a.max_steps))
    print(json.dumps({k: r[k] for k in ("timesteps", "snapshots_created", "opponents_sampled", "opponent_checkpoints_unchanged")} |
                     {"ranking": r["league"]["ranking"]}, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
