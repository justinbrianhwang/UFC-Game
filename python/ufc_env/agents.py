"""Resettable policies. Importing the core SDK never imports Torch or SB3."""
from __future__ import annotations
import importlib
import json
from pathlib import Path
from typing import Any, Protocol, runtime_checkable
import numpy as np
from . import _core
from .schema import AgentObservation, ACTION_SCHEMA_VERSION, OBSERVATION_SCHEMA_VERSION, schema_for_ruleset
from .rewards import RewardConfig, reward_from_dict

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
    """Frozen SB3 PPO policy plus schema/reward manifest; recurrent state clears every reset.

    ``device`` is ``"cpu"`` (default), ``"cuda"`` or ``"cuda:N"``; requesting CUDA where it is not
    available raises ``DeviceUnavailable`` (no silent CPU fallback). ``runtime`` records the device
    actually used and the torch/SB3/CUDA/cuDNN versions.

    Stochastic inference (``deterministic=False``) draws from a private RNG state seeded by
    ``reset(seed)``: the CPU generator, and for CUDA the generator of the policy's device, are saved
    and restored around every call with ``torch.random.fork_rng``, so the caller's and other agents'
    global torch RNG streams are left untouched. Torch RNG state is process-global, so this isolation
    holds for sequential use within a thread; do not call stochastic agents concurrently from several
    threads of one process (use separate processes, e.g. ``ufc-eval run --workers``).

    Latency: ``predict`` copies the action to host memory, which waits for queued CUDA work, so the
    wall-clock latency measured around ``act`` includes GPU execution time.
    """
    def __init__(self, checkpoint: str, manifest: str | None = None, deterministic: bool = True,
                 device: str = "cpu"):
        from stable_baselines3 import PPO
        from .devices import resolve_device, runtime_info
        self.device = resolve_device(device)
        path = Path(checkpoint)
        manifest_path = Path(manifest) if manifest else path.with_suffix('.manifest.json')
        self.manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
        # A manifest without "ruleset" predates 2.4.0 and is a Legacy (schema 1) policy.
        self.ruleset = self.manifest.get("ruleset", "legacy")
        schema = schema_for_ruleset(self.ruleset)
        expected = {"observation_schema_version": schema, "action_schema_version": schema}
        for key, value in expected.items():
            if self.manifest.get(key) != value: raise ValueError(f"Incompatible {key}")
        self.schema = schema
        self.reward_config = reward_from_dict(self.manifest['reward_config'], self.ruleset)
        self.model = PPO.load(path, device=self.device)
        if str(self.model.device) != self.device and not (self.device == 'cpu' and self.model.device.type == 'cpu'):
            raise RuntimeError(f"Policy loaded on {self.model.device}, expected {self.device}")
        from .schema import observation_space, action_space
        if self.model.observation_space != observation_space(schema) or self.model.action_space != action_space(schema):
            raise ValueError("Checkpoint spaces do not match the SDK schema")
        self.model.policy.set_training_mode(False)
        for parameter in self.model.policy.parameters(): parameter.requires_grad_(False)
        self.deterministic = deterministic
        self.runtime = runtime_info(self.device)
        self.cpu_rng_state = None; self.cuda_rng_state = None
        self.reset_recurrent_state()

    def reset_recurrent_state(self) -> None:
        self.state = None; self.episode_start = np.array([True], dtype=bool)
        hook = getattr(self.model.policy, 'reset_recurrent_state', None)
        if hook is not None: hook()

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        import torch
        # Refuse an incompatible match before the first action (never run a Legacy policy on schema 2 or
        # the reverse). Sessions always pass these keys; direct callers without them are not checked.
        session_ruleset = metadata.get("ruleset", self.ruleset) if isinstance(metadata, dict) else self.ruleset
        session_schema = metadata.get("observation_schema", self.schema) if isinstance(metadata, dict) else self.schema
        if session_ruleset != self.ruleset or session_schema != self.schema:
            raise ValueError(f"Policy was trained for ruleset {self.ruleset!r} (schema {self.schema}); this match uses "
                             f"{session_ruleset!r} (schema {session_schema})")
        seed = int(seed) % (2**63)
        self.cpu_rng_state = torch.Generator(device='cpu').manual_seed(seed).get_state()
        if self.device.startswith('cuda'):
            self.cuda_rng_state = torch.Generator(device=self.device).manual_seed(seed).get_state()
        self.reset_recurrent_state()

    def act(self, observation: AgentObservation) -> np.ndarray:
        if self.deterministic:
            action, self.state = self.model.predict(observation.vector, state=self.state,
                    episode_start=self.episode_start, deterministic=True)
        else:
            import torch
            if self.cpu_rng_state is None: raise RuntimeError("reset(seed) before stochastic inference")
            cuda_index = int(self.device.split(':')[1]) if self.device.startswith('cuda') else None
            with torch.random.fork_rng(devices=[] if cuda_index is None else [cuda_index]):
                torch.set_rng_state(self.cpu_rng_state)
                if cuda_index is not None: torch.cuda.set_rng_state(self.cuda_rng_state, cuda_index)
                action, self.state = self.model.predict(observation.vector, state=self.state,
                        episode_start=self.episode_start, deterministic=False)
                self.cpu_rng_state = torch.get_rng_state()
                if cuda_index is not None: self.cuda_rng_state = torch.cuda.get_rng_state(cuda_index)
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
