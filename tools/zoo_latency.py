"""Inference latency, observation cost and memory of model-zoo checkpoints (CPU unless --device is given).

    python tools/zoo_latency.py --zoo DIR --out report.json [--steps 600] [--device cpu]

For each family directory under ``--zoo`` (output of ``ufc-zoo smoke`` / ``train``) a separate Python process
loads the checkpoint with ``ZooPolicyAgent`` and plays ``--steps`` control steps of the manifest's match
setting (ruleset, fighters, side, observation mode) against native AI Easy. Reported per family: policy
``act`` latency (mean / median / p95 / max, milliseconds; wall clock, the first step reported separately
because it includes lazy initialisation), observation-building time per step for image modes (RGB
rendering by the CPU rasterizer), simulation steps per second of the whole loop, process RSS before
loading, after loading and at the end (MB, ``psutil``), torch thread count and versions. Timing numbers
depend on the machine and its load; they are measurements, not guarantees.
"""
from __future__ import annotations

import argparse
import json
import platform
from pathlib import Path
import statistics
import subprocess
import sys
import time


def child(directory: str, steps: int, device: str) -> dict:
    import psutil
    import torch
    proc = psutil.Process()
    rss0 = proc.memory_info().rss
    from ufc_env.agents import NativeAIAgent
    from ufc_env.core import MatchSession
    from ufc_env.visual import VisualConfig
    from ufc_env.zoo.policy import ZooPolicyAgent
    d = Path(directory)
    ckpt = d / ("model.pt" if (d / "model.pt").is_file() else "model.zip")
    t0 = time.perf_counter(); agent = ZooPolicyAgent(str(ckpt), device=device); load = time.perf_counter() - t0
    rss1 = proc.memory_info().rss
    m = agent.manifest
    visual = None
    if m.get("visual"):
        v = m["visual"]; h, w, c = v["shape"]
        visual = VisualConfig(width=w, height=h, grayscale=v["grayscale"], frame_stack=1 if c in (1, 3) else c // (1 if v["grayscale"] else 3),
                              camera=v["camera"], aspect=v["aspect"], hud=v["hud"], markers=v["markers"], background=v["background"])
    fa, fb = m["fighters"]
    agents = [agent, NativeAIAgent("Easy")] if m["side"] == 0 else [NativeAIAgent("Easy"), agent]
    s = MatchSession(fa, fb, agents=tuple(agents), ruleset=m["ruleset"], observation_mode=m["observation_mode"],
                     visual_config=visual, max_steps=steps)
    s.reset(20000)
    t0 = time.perf_counter()
    while s.category == "running": s.step()
    loop = time.perf_counter() - t0
    lat = [x * 1000 for x in s.latencies[m["side"]]]
    rest = lat[1:] or lat
    q = statistics.quantiles(rest, n=20) if len(rest) >= 20 else [max(rest)] * 19
    render = None
    if s.frames is not None:
        src = s.frames[m["side"]] if isinstance(s.frames, (list, tuple)) else s.frames
        secs = getattr(src, "render_seconds", None)
        if secs: render = {"frames": len(secs), "mean_ms": 1000 * statistics.fmean(secs), "max_ms": 1000 * max(secs)}
    out = {"family": m["family"], "observation_mode": m["observation_mode"], "parameters": m.get("parameters"),
           "checkpoint_bytes": ckpt.stat().st_size, "load_seconds": load, "steps": s.steps, "category": s.category,
           "act_ms": {"first": lat[0], "mean": statistics.fmean(rest), "median": statistics.median(rest), "p95": q[18], "max": max(rest)},
           "render": render, "loop_steps_per_second": s.steps / loop,
           "rss_mb": {"start": rss0 / 2**20, "after_load": rss1 / 2**20, "end": proc.memory_info().rss / 2**20},
           "torch": torch.__version__, "torch_threads": torch.get_num_threads(), "device": device}
    s.close()
    return out


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--zoo", required=True); p.add_argument("--out", required=True)
    p.add_argument("--steps", type=int, default=600); p.add_argument("--device", default="cpu")
    p.add_argument("--child", help=argparse.SUPPRESS)
    a = p.parse_args(argv)
    if a.child:
        print(json.dumps(child(a.child, a.steps, a.device))); return 0
    import psutil
    report = {"platform": platform.platform(), "processor": platform.processor(), "logical_cpus": psutil.cpu_count(),
              "python": platform.python_version(), "steps": a.steps, "families": []}
    for d in sorted(x for x in Path(a.zoo).iterdir() if x.is_dir() and (x / "model.manifest.json").is_file()):
        r = subprocess.run([sys.executable, __file__, "--zoo", a.zoo, "--out", a.out, "--steps", str(a.steps),
                            "--device", a.device, "--child", str(d)], capture_output=True, text=True)
        if r.returncode != 0:
            report["families"].append({"dir": d.name, "error": r.stderr[-1500:]}); print(d.name, "FAILED"); continue
        res = json.loads(r.stdout.strip().splitlines()[-1]); report["families"].append(res)
        print(f"{res['family']:16s} act mean {res['act_ms']['mean']:.3f} ms p95 {res['act_ms']['p95']:.3f} ms "
              f"loop {res['loop_steps_per_second']:.0f} steps/s rss {res['rss_mb']['end']:.0f} MB", flush=True)
    Path(a.out).write_text(json.dumps(report, indent=1), encoding="utf-8")
    return 0 if all("error" not in f for f in report["families"]) else 1


if __name__ == "__main__":
    raise SystemExit(main())
