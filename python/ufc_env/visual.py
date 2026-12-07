"""RGB observations rendered from the authoritative match state with the game's own scene and fighter
art (C++ ``SceneRenderer`` on a CPU rasterizer: no window, no GPU, no display). See
docs/VISUAL_OBSERVATIONS.md.

Rendering is read-only: it never consumes simulation random numbers, never advances time and never changes
the match (tested by comparing trajectories with rendering on and off).
"""
from __future__ import annotations

from collections import deque
from dataclasses import asdict, dataclass
import os
from pathlib import Path
import time
from typing import Any

import numpy as np

from . import _core

VISUAL_SCHEMA_VERSION = 1
PRESETS = {"84": (84, 84), "128": (128, 128), "224": (224, 224), "256": (256, 256)}
CAMERAS = ("arena", "broadcast")
ASPECTS = ("crop", "pad", "stretch")
VIEWS = ("absolute", "ego")


@dataclass(frozen=True)
class VisualConfig:
    """Image observation settings (validated, bounded)."""
    width: int = 84
    height: int = 84
    grayscale: bool = False
    frame_stack: int = 1          # last K sampled frames, stacked on the channel axis (oldest first)
    sample_every: int = 1         # render every N control steps; between samples the last frame is held
    camera: str = "arena"         # "arena": fixed widest game framing; "broadcast": the game's follow/zoom camera
    aspect: str = "crop"          # fitting the 16:9 view: crop (around the fighters), pad (letterbox), stretch
    view: str = "absolute"        # "absolute": the same arena image for both sides; "ego": mirrored so the
                                  # observer faces right (mirroring also mirrors stances and the markers' sides)
    background: bool = True       # the arena image (False: flat dark background)
    markers: bool = True          # the game's corner markers above the heads (side 0 red, side 1 blue)
    hud: bool = False             # simple health / stamina bars (no text)
    assets_dir: str | None = None # None: UFC_ASSETS_DIR, then a repository checkout; else procedural art

    def __post_init__(self) -> None:
        for name, lo, hi in (("width", 16, 512), ("height", 16, 512), ("frame_stack", 1, 8), ("sample_every", 1, 60)):
            v = getattr(self, name)
            if isinstance(v, bool) or not isinstance(v, int) or not lo <= v <= hi:
                raise ValueError(f"{name} must be an integer in {lo}..{hi}")
        if self.camera not in CAMERAS: raise ValueError(f"camera must be one of {CAMERAS}")
        if self.aspect not in ASPECTS: raise ValueError(f"aspect must be one of {ASPECTS}")
        if self.view not in VIEWS: raise ValueError(f"view must be one of {VIEWS}")

    @classmethod
    def preset(cls, name: str, **kwargs) -> "VisualConfig":
        w, h = PRESETS[str(name)]
        return cls(width=w, height=h, **kwargs)

    @property
    def channels(self) -> int:
        return (1 if self.grayscale else 3) * self.frame_stack

    @property
    def shape(self) -> tuple[int, int, int]:
        return (self.height, self.width, self.channels)

    def to_dict(self) -> dict:
        d = asdict(self); d["assets_dir"] = None if self.assets_dir is None else "<set>"   # no local paths in results
        return d

    def spec(self) -> dict:
        return {"version": VISUAL_SCHEMA_VERSION, "dtype": "uint8", "shape": list(self.shape), "range": [0, 255],
                "layout": "HWC, channels-last; RGB order (or luma); stacked frames oldest first",
                "grayscale": "round(0.299 R + 0.587 G + 0.114 B)" if self.grayscale else None,
                "frame_stack_initial_fill": "the first frame of the episode, repeated",
                "sampling": f"a new frame every {self.sample_every} control step(s); held in between",
                "state_time": "the frame shows the state after the step (the same state as the numeric observation)",
                **{k: v for k, v in self.to_dict().items() if k not in ("width", "height", "frame_stack")}}


def find_assets(explicit: str | None = None) -> str | None:
    """The game's assets/ directory, if one is available (sprites and arena art)."""
    if explicit:                                                                # an explicit folder must be valid
        if (Path(explicit) / "backgrounds" / "octagon.png").is_file(): return str(Path(explicit))
        raise FileNotFoundError(f"No game assets in {explicit!r} (expected backgrounds/octagon.png)")
    candidates = [os.environ.get("UFC_ASSETS_DIR")]
    candidates.append(str(Path(__file__).resolve().parents[2] / "assets"))      # repository checkout / editable
    candidates.append(str(Path.cwd() / "assets"))                               # run from a checkout or game folder
    for c in candidates:
        if c and (Path(c) / "backgrounds" / "octagon.png").is_file():
            return str(Path(c))
    return None


def to_gray(rgb: np.ndarray) -> np.ndarray:
    y = rgb[..., 0].astype(np.float32) * 0.299 + rgb[..., 1].astype(np.float32) * 0.587 + rgb[..., 2].astype(np.float32) * 0.114
    return np.clip(np.rint(y), 0, 255).astype(np.uint8)[..., None]


class FrameSource:
    """Renders one side's image observations for one FightEnv and keeps that side's frame stack."""

    def __init__(self, config: VisualConfig, side: int, renderer: Any | None = None):
        self.config = config
        self.side = side
        self.assets_dir = find_assets(config.assets_dir)
        self.renderer = renderer if renderer is not None else _core.Renderer(self.assets_dir or "")
        self.frames: deque[np.ndarray] = deque(maxlen=config.frame_stack)
        self.steps = 0
        self.render_seconds: list[float] = []

    def _render(self, env) -> np.ndarray:
        c = self.config
        mirror = c.view == "ego" and env.observe().fighters[self.side].facing < 0
        start = time.perf_counter()
        rgb = self.renderer.render(env, c.width, c.height, c.camera, c.aspect, c.background, c.hud, c.markers, mirror)
        self.render_seconds.append(time.perf_counter() - start)
        return to_gray(rgb) if c.grayscale else rgb

    def reset(self, env, *, reset_renderer: bool = True) -> None:
        if reset_renderer: self.renderer.reset(env)
        self.steps = 0
        self.frames.clear()
        first = self._render(env)
        for _ in range(self.config.frame_stack): self.frames.append(first)

    def after_step(self, env) -> bool:
        """Call once after every simulation step (the renderer is advanced by the owner). Returns True if a
        new frame was sampled."""
        self.steps += 1
        if self.steps % self.config.sample_every: return False
        self.frames.append(self._render(env))
        return True

    def push(self, frame: np.ndarray) -> None:
        """Insert an (already perturbed) frame instead of the last sampled one."""
        self.frames[-1] = frame

    def observation(self) -> np.ndarray:
        out = np.concatenate(list(self.frames), axis=2) if len(self.frames) > 1 else self.frames[-1].copy()
        out.flags.writeable = False
        return out
