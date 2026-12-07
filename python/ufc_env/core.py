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
from .schema import (ACTION_NVECS, ACTION_NVECS_V2, CONTROL_DT, AgentObservation, encode_observation,
                     schema_for_ruleset)
from .rewards import AdvancedRewardConfig, RewardConfig
from .schema import OBSERVATION_MODES, observation_space as _obs_space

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
                 reward_config: RewardConfig | AdvancedRewardConfig | None = None, ruleset: str = "legacy",
                 observation_mode: str = "state", visual_config=None, perturbation=None):
        """``ruleset`` "legacy" (default: the v2.3.0 rules, observation/action schema 1) or "advanced"
        (ruleset advanced-1, observation/action schema 2, default reward ``reward_v2`` terminal-only).

        ``observation_mode``: "state" (default), "rgb", "multimodal" or "semantic" (docs/VISUAL_OBSERVATIONS.md);
        ``visual_config``: a ``VisualConfig`` for the image modes; ``perturbation``: a ``PerturbationConfig``
        applied in the observation layer only (docs/ROBUSTNESS.md)."""
        if observation_mode not in OBSERVATION_MODES: raise ValueError(f"observation_mode must be one of {OBSERVATION_MODES}")
        self.observation_mode = observation_mode
        from .visual import VisualConfig
        from .perturb import PerturbationConfig
        if visual_config is not None and not isinstance(visual_config, VisualConfig): raise TypeError("visual_config must be a VisualConfig")
        if perturbation is not None and not isinstance(perturbation, PerturbationConfig): raise TypeError("perturbation must be a PerturbationConfig")
        self.visual_config = (visual_config or VisualConfig()) if observation_mode in ("rgb", "multimodal") else None
        self.perturbation = perturbation if perturbation is not None and not perturbation.clean else None
        self.renderer = None; self.frames = None
        if isinstance(max_steps, bool) or not isinstance(max_steps, int) or max_steps <= 0:
            raise ValueError("max_steps must be a positive integer")
        self.schema = schema_for_ruleset(ruleset)
        self.ruleset = ruleset
        self.fighters = (fighter_a, fighter_b)
        self.native = _core.FightEnv(fighter_a, fighter_b, rounds, ruleset)
        if len(agents) != 2 or (agents[0] is not None and agents[0] is agents[1]):
            raise ValueError("Use two independent agent instances")
        self.agents = agents
        self.max_steps = max_steps
        if reward_config is None: reward_config = AdvancedRewardConfig() if ruleset == "advanced" else RewardConfig()
        if isinstance(reward_config, AdvancedRewardConfig) and ruleset != "advanced":
            raise ValueError("reward_v2 needs the advanced ruleset")
        self.reward_config = reward_config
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
        self._start_observation_layer(root)
        self.latencies: list[list[float]] = [[], []]
        self.returns = [0.0, 0.0]
        self.stats = [self.native.stats(i) for i in range(2)]
        try:
            for i, agent in enumerate(self.agents):
                if agent is not None:
                    if getattr(agent, "privileged", False): agent.bind_env(self.native, i, self.fighters[i])
                    agent.reset(policy_seeds[i], {"side": i, "fighters": self.fighters, "seeds": deepcopy(self.seeds),
                                                  "ruleset": self.ruleset, "observation_schema": self.schema,
                                                  "action_schema": self.schema, "observation_mode": self.observation_mode})
        except Exception as exc:
            self._fail(exc)
        return self.observations()

    def _start_observation_layer(self, root: int) -> None:
        """Renderer, frame stacks and perturbation streams for a new episode (only what the mode needs)."""
        self.state_perturbers = self.frame_perturbers = None
        if self.perturbation is not None:
            from .perturb import FramePerturber, StatePerturber
            low = _obs_space(self.schema).low
            self.state_perturbers = [StatePerturber(self.perturbation, low, root, i) for i in range(2)]
            self.frame_perturbers = [FramePerturber(self.perturbation, root, i) for i in range(2)]
        if self.visual_config is not None:
            from .visual import FrameSource
            if self.renderer is None:
                self.frames = [FrameSource(self.visual_config, 0), None]
                self.renderer = self.frames[0].renderer
                self.frames[1] = FrameSource(self.visual_config, 1, renderer=self.renderer)
            self.renderer.reset(self.native)
            for i, f in enumerate(self.frames):
                f.reset(self.native, reset_renderer=False)
                if self.frame_perturbers: f.push(self.frame_perturbers[i](f.frames[-1]))
        self._obs = self._build_observations()

    def _after_step_observation_layer(self) -> None:
        if self.visual_config is not None:
            self.renderer.advance(self.native)
            for i, f in enumerate(self.frames):
                if f.after_step(self.native) and self.frame_perturbers: f.push(self.frame_perturbers[i](f.frames[-1]))
        self._obs = self._build_observations()

    def _build_observations(self) -> tuple[AgentObservation, AgentObservation]:
        data = self.raw.to_dict()
        mode = self.observation_mode
        out = []
        for i in range(2):
            obs = encode_observation(data, i, self.fighters, self.schema)
            mask = self.action_mask(i) if self.schema == 2 else None
            if mode == "state" and self.state_perturbers is None:
                out.append(obs if mask is None else AgentObservation(obs.vector, i, action_mask=mask)); continue
            vector = self.state_perturbers[i](obs.vector) if self.state_perturbers else obs.vector
            image = self.frames[i].observation() if mode in ("rgb", "multimodal") else None
            text = None
            if mode == "semantic":
                from .semantic import describe
                text = describe(AgentObservation(vector, i))
            if mode == "rgb":
                vector = np.zeros(0, dtype=np.float32); vector.flags.writeable = False
            out.append(AgentObservation(vector, i, image=image, text=text, mode=mode, action_mask=mask))
        return tuple(out)

    def observations(self) -> tuple[AgentObservation, AgentObservation]:
        return self._obs

    def action_mask(self, side: int) -> np.ndarray:
        """Public, advisory availability mask for the training action vector of ``side``.

        One boolean per value of every action dimension, concatenated (schema 1: 22 values, schema 2:
        39). Only the grapple and stance-switch dimensions are ever restricted (from public state:
        position, role, distance, an active submission, whether a switch can start). Choosing a masked
        value is not an error: the engine treats it as a tactical no-op. Policies that do not consume the
        mask are not mask-aware.
        """
        if side not in (0, 1): raise ValueError("side must be 0 or 1")
        nvec = ACTION_NVECS_V2 if self.schema == 2 else ACTION_NVECS
        mask = np.ones(sum(nvec), dtype=bool)
        if self.schema == 2:
            legal = int(self.native.legal_grapple_mask(side))
            start = sum(nvec[:5])
            mask[start:start + nvec[5]] = [(legal >> i) & 1 == 1 for i in range(nvec[5])]
            if not self.native.can_switch_stance(side): mask[start + nvec[5] + 1] = False
        return mask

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
            commands = [to_native(actions[i], self.raw.fighters[i].facing, self.schema) for i in range(2)]
            previous = self.raw
            adv_before = previous.to_dict().get("advanced") if self.schema == 2 else None
            result = self.native.step(*commands)
            self.raw = result.observation; self.steps += 1
            self._after_step_observation_layer()
            new_stats = [self.native.stats(i) for i in range(2)]
            terminated = bool(result.done)
            truncated = self.steps >= self.max_steps and not terminated
            if terminated: self.category = "natural"
            elif truncated: self.category = "truncated"
            info = {"category": self.category, "steps": self.steps, "seeds": deepcopy(self.seeds),
                    "result": self.native.result(), "stats": deepcopy(new_stats)}
            if isinstance(self.reward_config, AdvancedRewardConfig):
                adv_after = self.raw.to_dict().get("advanced")
                parts = [self.reward_config.components(self.stats[i], new_stats[i],
                         self.raw.fighters[i].stamina - previous.fighters[i].stamina, self.raw.winner, i, terminated,
                         adv_before, adv_after) for i in range(2)]
                rewards = tuple(float(sum(p.values())) for p in parts)
                info["reward_components"] = parts
            else:
                rewards = tuple(self.reward_config.transition(self.stats[i], new_stats[i],
                                self.raw.fighters[i].stamina - previous.fighters[i].stamina,
                                self.raw.winner, i, terminated) for i in range(2))
            if self.schema == 2:
                info["ruleset"] = self.ruleset
                info["grappling"] = [self.native.grappling(i) for i in range(2)]
                info["events"] = [str(e.type).split(".")[-1] for e in result.events]
            self.stats = new_stats
            self.returns = [self.returns[i] + rewards[i] for i in range(2)]
            return Transition(self.observations(), rewards, terminated, truncated, info)
        except Exception as exc:
            self._fail(exc)

    def close(self) -> None:
        if not self.closed:
            self.closed = True
            for agent in self.agents:
                if agent is not None: agent.close()
