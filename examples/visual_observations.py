"""State, RGB, multimodal and semantic observations of the same advanced match (no window, CPU only).

    python examples/visual_observations.py --out runs/visual_demo [--steps 600] [--size 128]

Uses the game assets from UFC_ASSETS_DIR or a repository checkout when available (painted sprites and arena),
otherwise the game's procedural fighter art on a plain arena. Writes a few PNG frames (needs Pillow) and
prints the shapes and one semantic description.
"""
import argparse
from pathlib import Path

import numpy as np

from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.visual import VisualConfig, find_assets


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True); ap.add_argument("--steps", type=int, default=600)
    ap.add_argument("--size", type=int, default=128)
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=False)
    cfg = VisualConfig(width=a.size, height=a.size, frame_stack=2, hud=True)
    s = MatchSession(7, 1, agents=(NativeAIAgent("Hard"), NativeAIAgent("Normal")), ruleset="advanced",
                     observation_mode="multimodal", visual_config=cfg, max_steps=a.steps)
    obs = s.reset(2026)
    print("assets:", "game assets" if find_assets() else "procedural fallback art")
    print("state vector:", obs[0].vector.shape, obs[0].vector.dtype, "| image:", obs[0].image.shape, obs[0].image.dtype)
    frames = []
    while s.category == "running":
        obs = s.step().observations
        if s.steps % 100 == 0: frames.append(obs[0].image[..., -3:])
    try:
        from PIL import Image
        for i, f in enumerate(frames): Image.fromarray(np.ascontiguousarray(f)).save(out / f"frame_{i:02d}.png")
        print(f"wrote {len(frames)} frames to {out}")
    except ImportError:
        print("Pillow not installed: frames not written")
    sem = MatchSession(7, 1, agents=(NativeAIAgent("Hard"), NativeAIAgent("Normal")), ruleset="advanced",
                       observation_mode="semantic", max_steps=200)
    o = sem.reset(2026)
    for _ in range(150): o = sem.step().observations
    print("semantic:", o[0].text)
    print("mean render time per frame: %.2f ms" % (1000 * np.mean(s.frames[0].render_seconds)))


if __name__ == "__main__":
    main()
