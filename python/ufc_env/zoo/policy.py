"""Frozen inference for every model-zoo family (``ZooPolicyAgent``)."""
from __future__ import annotations

import json
from pathlib import Path
from typing import Any

import numpy as np

from ..agents import NoopAgent
from ..devices import resolve_device
from .catalogue import action_table
from .wrappers import HistoryBuffer

ALGORITHMS = ("dqn", "ppo_mlp", "ppo_lstm", "ppo_transformer", "bc", "cnn_ppo", "vit_ppo", "multimodal_ppo", "selfplay_ppo")


def load_model(family: str, path: Path, device: str):
    if family == "dqn":
        from stable_baselines3 import DQN
        return DQN.load(path, device=device)
    if family == "ppo_lstm":
        from sb3_contrib import RecurrentPPO
        return RecurrentPPO.load(path, device=device)
    if family == "bc":
        import torch
        from .networks import BCNetwork
        blob = torch.load(path, map_location=device, weights_only=True)
        net = BCNetwork(int(blob["obs_dim"]), tuple(int(n) for n in blob["nvec"]), int(blob["hidden"]))
        net.load_state_dict(blob["state_dict"]); net.eval()
        return net
    from stable_baselines3 import PPO
    return PPO.load(path, device=device)


class ZooPolicyAgent(NoopAgent):
    """A frozen model-zoo policy. ``reset`` refuses a match whose ruleset, schema or observation mode differs
    from the manifest (before the first action). Recurrent state and history reset every episode, so nothing
    leaks between opponents, matches or workers."""
    def __init__(self, checkpoint: str, manifest: str | None = None, deterministic: bool = True, device: str = "cpu"):
        path = Path(checkpoint)
        self.manifest = json.loads((Path(manifest) if manifest else path.with_suffix(".manifest.json")).read_text(encoding="utf-8"))
        self.family = self.manifest["family"]
        if self.family not in ALGORITHMS: raise ValueError(f"Unknown model family {self.family!r}")
        self.device = resolve_device(device)
        self.model = load_model(self.family, path, self.device)
        if self.family != "bc":
            self.model.policy.set_training_mode(False)
            for p in self.model.policy.parameters(): p.requires_grad_(False)
        self.deterministic = deterministic
        self.ruleset = self.manifest["ruleset"]; self.schema = self.manifest["action_schema"]
        self.mode = self.manifest["observation_mode"]
        self.table = action_table(self.schema) if self.manifest.get("action_catalogue") else None
        self.window = self.manifest.get("history_window")
        self.image_shape = tuple(self.manifest["visual"]["shape"]) if self.manifest.get("visual") else None
        self.privileged = False

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        if isinstance(metadata, dict):
            got = (metadata.get("ruleset"), metadata.get("observation_schema"), metadata.get("observation_mode", "state"))
            want = (self.ruleset, self.manifest["observation_schema"], self.mode)
            if got != want:
                raise ValueError(f"Policy needs (ruleset, observation schema, mode) = {want}; this match uses {got}")
        self.state = None
        self.episode_start = np.array([True], dtype=bool)
        self.history = HistoryBuffer(self.window, self.manifest["observation_dim"]) if self.window else None
        self.rng_seed = int(seed) % (2**63)
        self.cpu_rng_state = None
        if not self.deterministic:
            import torch
            self.cpu_rng_state = torch.Generator(device="cpu").manual_seed(self.rng_seed).get_state()

    def _input(self, observation):
        # copies: observations are read-only arrays, torch wants writable ones
        if self.mode == "rgb": x = np.array(observation.image)
        elif self.mode == "multimodal": x = {"state": np.array(observation.vector), "rgb": np.array(observation.image)}
        else: x = np.array(observation.vector)
        if self.image_shape is not None:
            image = observation.image
            if image is None or tuple(image.shape) != self.image_shape:
                raise ValueError(f"Policy expects images of shape {self.image_shape}")
        if self.history is not None:
            first = len(self.history.rows) == 0
            x = self.history.reset(x) if first else self.history.push(x)
        return x

    def act(self, observation) -> np.ndarray:
        x = self._input(observation)
        if self.family == "bc":
            return self.model.predict(np.asarray(x, dtype=np.float32))
        if self.deterministic:
            action, self.state = self.model.predict(x, state=self.state, episode_start=self.episode_start, deterministic=True)
        else:
            import torch
            with torch.random.fork_rng(devices=[]):
                torch.set_rng_state(self.cpu_rng_state)
                action, self.state = self.model.predict(x, state=self.state, episode_start=self.episode_start, deterministic=False)
                self.cpu_rng_state = torch.get_rng_state()
        self.episode_start[:] = False
        action = np.asarray(action)
        if self.table is not None: return self.table[int(action.reshape(-1)[0])].copy()
        return action.astype(np.int64)
