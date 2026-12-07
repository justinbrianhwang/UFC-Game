"""Versioned observation perturbations (docs/ROBUSTNESS.md). Applied in the observation layer only: the
simulation, rewards and statistics never see them. Each side has its own random stream derived from the
episode root seed, so a perturbation schedule is reproducible and independent of policy streams.
"""
from __future__ import annotations

from collections import deque
from dataclasses import asdict, dataclass
import math

import numpy as np

PERTURBATION_VERSION = "perturb_v1"


@dataclass(frozen=True)
class PerturbationConfig:
    version: str = PERTURBATION_VERSION
    # numeric observation
    state_noise_std: float = 0.0        # Gaussian noise added to every value, then clipped to the field range
    feature_dropout: float = 0.0        # per value and step: replaced by the missing value 0.0
    observation_delay: int = 0          # the agent sees the observation from k steps earlier
    observation_interval: int = 1       # a new numeric observation every k steps; held in between
    # image observation (applied to each newly sampled frame)
    image_noise_std: float = 0.0        # Gaussian noise in 0..255 units, rounded and clipped
    image_occlusion: float = 0.0        # probability that a sampled frame gets a grey occluding rectangle
    occlusion_size: float = 0.3         # rectangle side as a fraction of the image side
    frame_dropout: float = 0.0          # probability that a newly sampled frame is lost (the previous one is held)
    frame_delay: int = 0                # frames are delivered k samples late

    def __post_init__(self) -> None:
        if self.version != PERTURBATION_VERSION: raise ValueError("Unknown perturbation version")
        for name in ("state_noise_std", "image_noise_std"):
            v = getattr(self, name)
            if not math.isfinite(v) or v < 0: raise ValueError(f"{name} must be finite and >= 0")
        for name in ("feature_dropout", "image_occlusion", "frame_dropout"):
            v = getattr(self, name)
            if not math.isfinite(v) or not 0 <= v <= 1: raise ValueError(f"{name} must be in [0, 1]")
        if not 0 < self.occlusion_size <= 1: raise ValueError("occlusion_size must be in (0, 1]")
        for name, hi in (("observation_delay", 120), ("observation_interval", 60), ("frame_delay", 30)):
            v = getattr(self, name)
            if isinstance(v, bool) or not isinstance(v, int) or not (1 if name == "observation_interval" else 0) <= v <= hi:
                raise ValueError(f"{name} out of range")

    @property
    def clean(self) -> bool:
        return self == PerturbationConfig()

    def to_dict(self) -> dict:
        return asdict(self)


def perturbation_seed(root: int, side: int) -> np.random.SeedSequence:
    """Independent stream per side: never shares state with the environment or the policies."""
    return np.random.SeedSequence([int(root) & 0xFFFFFFFFFFFFFFFF, 0x7065727475726221, side])


class StatePerturber:
    """Delay / hold / noise / dropout for one side's numeric observation (applied once per step)."""

    def __init__(self, config: PerturbationConfig, low: np.ndarray, root: int, side: int):
        self.c = config; self.low = low
        self.rng = np.random.default_rng(perturbation_seed(root, side).spawn(2)[0])
        self.history: deque[np.ndarray] = deque(maxlen=config.observation_delay + 1)
        self.held: np.ndarray | None = None
        self.steps = 0
        self.counts = {"dropped_values": 0, "held_steps": 0}

    def __call__(self, clean: np.ndarray) -> np.ndarray:
        c = self.c
        if not self.history:                                        # reset: the delay line starts full
            for _ in range(c.observation_delay + 1): self.history.append(clean)
        else:
            self.history.append(clean)
        out = self.history[0]
        if self.held is not None and self.steps % c.observation_interval:
            self.steps += 1; self.counts["held_steps"] += 1
            return self.held
        self.steps += 1
        out = out.astype(np.float32, copy=True)
        if c.state_noise_std > 0: out = out + self.rng.normal(0.0, c.state_noise_std, out.shape).astype(np.float32)
        if c.feature_dropout > 0:
            drop = self.rng.random(out.shape) < c.feature_dropout
            out[drop] = 0.0; self.counts["dropped_values"] += int(drop.sum())
        out = np.clip(out, self.low, 1).astype(np.float32)
        out.flags.writeable = False
        self.held = out
        return out


class FramePerturber:
    """Noise / occlusion / dropout / delay for one side's newly sampled frames."""

    def __init__(self, config: PerturbationConfig, root: int, side: int):
        self.c = config
        self.rng = np.random.default_rng(perturbation_seed(root, side).spawn(2)[1])
        self.queue: deque[np.ndarray] = deque()
        self.last: np.ndarray | None = None
        self.counts = {"dropped_frames": 0, "occluded_frames": 0}

    def __call__(self, frame: np.ndarray) -> np.ndarray:
        c = self.c
        if self.last is None:                                       # first frame of the episode: delivered as is
            self.last = frame
            for _ in range(c.frame_delay): self.queue.append(frame)
            return frame
        if c.frame_dropout > 0 and self.rng.random() < c.frame_dropout:
            self.counts["dropped_frames"] += 1
            return self.last
        f = frame
        if c.image_noise_std > 0:
            f = np.clip(np.rint(f.astype(np.float32) + self.rng.normal(0.0, c.image_noise_std, f.shape)), 0, 255).astype(np.uint8)
        if c.image_occlusion > 0 and self.rng.random() < c.image_occlusion:
            h, w = f.shape[:2]; oh, ow = max(1, int(h * c.occlusion_size)), max(1, int(w * c.occlusion_size))
            y, x = int(self.rng.integers(0, h - oh + 1)), int(self.rng.integers(0, w - ow + 1))
            f = f.copy(); f[y:y + oh, x:x + ow] = 128
            self.counts["occluded_frames"] += 1
        self.queue.append(f)
        out = self.queue.popleft() if len(self.queue) > c.frame_delay else self.last
        self.last = out
        return out
