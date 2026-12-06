"""Resettable policies. Importing the core SDK never imports Torch or SB3."""
from __future__ import annotations
import importlib
import json
from pathlib import Path
from typing import Any, Protocol, runtime_checkable
import numpy as np
from . import _core
from .schema import AgentObservation, ACTION_SCHEMA_VERSION, OBSERVATION_SCHEMA_VERSION
from .rewards import RewardConfig

@runtime_checkable
class Agent(Protocol):
    def reset(self, seed: int, metadata: dict[str, Any]) -> None: ...
    def act(self, observation: AgentObservation) -> Any: ...
    def close(self) -> None: ...

class NoopAgent:
    privileged = False
    carries_state_across_matches = False
    def reset(self, seed: int, metadata: dict[str, Any]) -> None: pass
    def act(self, observation: AgentObservation) -> dict: return {}
    def close(self) -> None: pass

class ScriptedAgent(NoopAgent):
    """Approach and jab; cadence jitter uses only this agent's seed stream."""
    def __init__(self, cadence: int = 18):
        if cadence < 1: raise ValueError("cadence must be positive")
        self.cadence = cadence

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        self.rng = np.random.default_rng(seed); self.timer = 0

    def act(self, observation: AgentObservation) -> dict:
        d = observation.to_dict()
        if not d['round_phase.fighting']: return {}
        self.timer -= 1
        strike = self.timer <= 0
        if strike: self.timer = self.cadence + int(self.rng.integers(0, 4))
        distance = abs(d['self.signed_distance']) * 1420
        return {"moveDir": 1 if distance > 130 else 0, "hasAttack": strike, "attack": 0}

class NativeAIAgent(NoopAgent):
    """Privileged reference AI; bind_env is used only for explicitly privileged agents."""
    privileged = True
    def __init__(self, difficulty: str = "Normal", adaptive: bool = False):
        try: self.difficulty = getattr(_core.Difficulty, difficulty)
        except AttributeError as exc: raise ValueError("Unknown difficulty") from exc
        self.adaptive = adaptive
        self.controller = None

    def bind_env(self, env: _core.FightEnv, side: int, fighter: int) -> None:
        self.env = env; self.side = side; self.fighter = fighter

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        if not hasattr(self, 'env'): raise RuntimeError("NativeAIAgent requires MatchSession or UFCGymEnv")
        self.controller = _core.NativeController(self.fighter, self.difficulty, self.adaptive, _core.native_seed_for(seed))

    def act(self, observation: AgentObservation) -> _core.FighterCommand:
        cmd = self.controller.act(self.env, self.side)
        # Controller emits screen coordinates; the public action boundary is ego-centric.
        cmd.moveDir *= self.env.observe().fighters[self.side].facing
        return cmd

    def close(self) -> None:
        self.controller = None
        if hasattr(self, 'env'): del self.env

class SB3PolicyAgent(NoopAgent):
    """Frozen PPO policy plus schema/reward manifest; recurrent state clears every reset."""
    def __init__(self, checkpoint: str, manifest: str | None = None, deterministic: bool = True,
                 device: str = "cpu"):
        from stable_baselines3 import PPO
        path = Path(checkpoint)
        manifest_path = Path(manifest) if manifest else path.with_suffix('.manifest.json')
        self.manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
        expected = {"observation_schema_version": OBSERVATION_SCHEMA_VERSION,
                    "action_schema_version": ACTION_SCHEMA_VERSION}
        for key, value in expected.items():
            if self.manifest.get(key) != value: raise ValueError(f"Incompatible {key}")
        self.reward_config = RewardConfig(**self.manifest['reward_config'])
        self.model = PPO.load(path, device=device)
        from .schema import observation_space, action_space
        if self.model.observation_space != observation_space() or self.model.action_space != action_space():
            raise ValueError("Checkpoint spaces do not match the SDK schema")
        self.model.policy.set_training_mode(False)
        for parameter in self.model.policy.parameters(): parameter.requires_grad_(False)
        self.deterministic = deterministic
        self.reset_recurrent_state()

    def reset_recurrent_state(self) -> None:
        self.state = None; self.episode_start = np.array([True], dtype=bool)
        hook = getattr(self.model.policy, 'reset_recurrent_state', None)
        if hook is not None: hook()

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        # Torch RNG is process-global; keep a private saved RNG state for optional stochastic inference.
        import torch
        self.rng_state = torch.Generator(device='cpu').manual_seed(seed % (2**63)).get_state()
        self.reset_recurrent_state()

    def act(self, observation: AgentObservation) -> np.ndarray:
        if self.deterministic:
            action, self.state = self.model.predict(observation.vector, state=self.state,
                    episode_start=self.episode_start, deterministic=True)
        else:
            import torch
            if self.model.device.type != 'cpu': raise ValueError("Seed-isolated stochastic inference requires CPU")
            with torch.random.fork_rng(devices=[]):
                torch.set_rng_state(self.rng_state)
                action, self.state = self.model.predict(observation.vector, state=self.state,
                        episode_start=self.episode_start, deterministic=False)
                self.rng_state = torch.get_rng_state()
        self.episode_start[:] = False
        return action


def load_agent(spec: dict[str, Any]) -> Agent:
    """Load trusted Python code only: a plugin spec is executable code, not a sandbox."""
    if not isinstance(spec, dict) or set(spec) - {'class', 'kwargs', 'checkpoint'}:
        raise ValueError("Agent spec requires class, optional kwargs and checkpoint")
    module_name, separator, class_name = spec['class'].partition(':')
    if not separator or not module_name or not class_name: raise ValueError("Use package.module:ClassName")
    cls = getattr(importlib.import_module(module_name), class_name)
    kwargs = dict(spec.get('kwargs', {}))
    if 'checkpoint' in spec:
        if 'checkpoint' in kwargs: raise ValueError("checkpoint specified twice")
        kwargs['checkpoint'] = spec['checkpoint']
    agent = cls(**kwargs)
    if not isinstance(agent, Agent): raise TypeError("Agent must implement reset, act and close")
    return agent
