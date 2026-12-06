"""Synchronous two-agent stepping. Simulation time never depends on inference latency."""
from __future__ import annotations
from copy import deepcopy
from dataclasses import dataclass
import secrets
import time
from typing import Any
import numpy as np
from . import _core
from .actions import to_native
from .schema import CONTROL_DT, AgentObservation, encode_observation
from .rewards import RewardConfig

class AgentFailure(RuntimeError):
    """A failed episode, distinct from a natural result or budget truncation."""

@dataclass(frozen=True)
class Transition:
    observations: tuple[AgentObservation, AgentObservation]
    rewards: tuple[float, float]
    terminated: bool
    truncated: bool
    info: dict[str, Any]

class MatchSession:
    """Own one isolated native match. Do not access one session concurrently from threads."""
    def __init__(self, fighter_a: int = 0, fighter_b: int = 1, rounds: int = 3,
                 agents: tuple[Any, Any] = (None, None), max_steps: int = 20000,
                 reward_config: RewardConfig | None = None):
        if isinstance(max_steps, bool) or not isinstance(max_steps, int) or max_steps <= 0:
            raise ValueError("max_steps must be a positive integer")
        self.fighters = (fighter_a, fighter_b)
        self.native = _core.FightEnv(fighter_a, fighter_b, rounds)
        if len(agents) != 2 or (agents[0] is not None and agents[0] is agents[1]):
            raise ValueError("Use two independent agent instances")
        self.agents = agents
        self.max_steps = max_steps
        self.reward_config = reward_config or RewardConfig()
        self.category = "uninitialized"
        self.closed = False

    def reset(self, seed: int | None = None, *, policy_seeds: tuple[int, int] | None = None) -> tuple[AgentObservation, AgentObservation]:
        if seed is None: seed = secrets.randbits(64)
        if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 2**64:
            raise ValueError("seed must be an unsigned 64-bit integer or None")
        root = int(seed)
        streams = np.random.SeedSequence(root).spawn(3)
        policy_seeds = list(policy_seeds) if policy_seeds is not None else [int(s.generate_state(1, dtype=np.uint64)[0]) for s in streams[1:]]
        # The explicit root maps directly to the native match seed. The independent environment
        # child stream is reserved for wrapper randomness, without consuming policy streams.
        self.env_rng = np.random.default_rng(streams[0])
        self.seeds = {"root": root, "native": _core.native_seed_for(root), "policies": policy_seeds,
                      "environment_stream": int(streams[0].generate_state(1, dtype=np.uint64)[0])}
        self.raw = self.native.reset(self.seeds["native"])
        self.steps = 0; self.category = "running"; self.error = ""; self.closed = False
        self.latencies: list[list[float]] = [[], []]
        self.returns = [0.0, 0.0]
        self.stats = [self.native.stats(i) for i in range(2)]
        try:
            for i, agent in enumerate(self.agents):
                if agent is not None:
                    if getattr(agent, "privileged", False): agent.bind_env(self.native, i, self.fighters[i])
                    agent.reset(policy_seeds[i], {"side": i, "fighters": self.fighters, "seeds": deepcopy(self.seeds)})
        except Exception as exc:
            self._fail(exc)
        return self.observations()

    def observations(self) -> tuple[AgentObservation, AgentObservation]:
        data = self.raw.to_dict()
        return tuple(encode_observation(data, i, self.fighters) for i in range(2))

    def _fail(self, exc: Exception) -> None:
        self.category = "failed"; self.error = f"{type(exc).__name__}: {exc}"
        raise AgentFailure(self.error) from exc

    def step(self, actions: tuple[Any, Any] | None = None) -> Transition:
        """Compute both policies from one snapshot, validate both, then advance once."""
        if self.category != "running": raise RuntimeError("Episode is not running; reset before stepping")
        try:
            if actions is None:
                observations = self.observations()
                supplied = []
                for i, agent in enumerate(self.agents):
                    start = time.perf_counter()
                    try: supplied.append({} if agent is None else agent.act(observations[i]))
                    finally: self.latencies[i].append(time.perf_counter() - start)
                actions = tuple(supplied)
            if len(actions) != 2: raise ValueError("Submit exactly two simultaneous actions")
            commands = [to_native(actions[i], self.raw.fighters[i].facing) for i in range(2)]
            previous = self.raw
            result = self.native.step(*commands)
            self.raw = result.observation; self.steps += 1
            new_stats = [self.native.stats(i) for i in range(2)]
            terminated = bool(result.done)
            truncated = self.steps >= self.max_steps and not terminated
            if terminated: self.category = "natural"
            elif truncated: self.category = "truncated"
            rewards = tuple(self.reward_config.transition(self.stats[i], new_stats[i],
                            self.raw.fighters[i].stamina - previous.fighters[i].stamina,
                            self.raw.winner, i, terminated) for i in range(2))
            self.stats = new_stats
            self.returns = [self.returns[i] + rewards[i] for i in range(2)]
            return Transition(self.observations(), rewards, terminated, truncated,
                              {"category": self.category, "steps": self.steps, "seeds": deepcopy(self.seeds),
                               "result": self.native.result(), "stats": deepcopy(new_stats)})
        except Exception as exc:
            self._fail(exc)

    def close(self) -> None:
        if not self.closed:
            self.closed = True
            for agent in self.agents:
                if agent is not None: agent.close()
