"""Measure ufc-eval throughput for several worker counts on this machine.

    python tools/bench_parallel.py --workers 1 2 4 8 --out DIR [--config examples/parallel_benchmark.toml]

For every worker count the same configuration runs into a fresh directory. Reported per run:
wall-clock seconds, matches/s, simulation steps/s, speedup vs 1 worker, average CPU utilisation of the
process tree (sum of CPU time / wall time / logical CPUs) and peak resident memory (sum over the parent
and worker processes of their peak RSS, sampled every 0.2 s). It also checks that every run produced the
same rows as the 1-worker run apart from timing fields. Needs ``psutil`` (only for CPU/memory figures).
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import threading
import time

TIMING = ("latency_a", "latency_b")


def sample(proc, stop, peaks):
    import psutil
    try:
        root = psutil.Process(proc.pid)
    except psutil.Error:
        return
    seen = {}
    while not stop.is_set():
        try:
            for p in [root] + root.children(recursive=True):
                try:
                    mem = p.memory_info()
                    rss = getattr(mem, "peak_wset", None) or mem.rss
                    t = p.cpu_times()
                    seen[p.pid] = (max(seen.get(p.pid, (0, 0))[0], rss), t.user + t.system)
                except psutil.Error:
                    pass
        except psutil.Error:
            break
        peaks["peak_rss_sum"] = max(peaks.get("peak_rss_sum", 0), sum(v[0] for v in seen.values()))
        peaks["cpu_seconds"] = sum(v[1] for v in seen.values())
        peaks["processes"] = max(peaks.get("processes", 0), len(seen))
        time.sleep(0.2)


def rows(directory: Path):
    return [{k: v for k, v in json.loads(line).items() if k not in TIMING}
            for line in (directory / "matches.jsonl").read_text(encoding="utf-8").splitlines()]


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--workers", type=int, nargs="+", default=[1, 2, 4, 8])
    p.add_argument("--config", default=str(Path(__file__).resolve().parents[1] / "examples" / "parallel_benchmark.toml"))
    p.add_argument("--out", required=True)
    a = p.parse_args(argv)
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    try:
        import psutil  # noqa: F401
        have_psutil = True
    except ImportError:
        have_psutil = False
    results = []
    for w in a.workers:
        if w > (os.cpu_count() or 1):
            results.append({"workers": w, "skipped": f"only {os.cpu_count()} logical CPUs"}); continue
        target = out / f"workers_{w}"
        cmd = [sys.executable, "-m", "ufc_env.evaluation", "run", a.config, "--out", str(target), "--workers", str(w)]
        start = time.perf_counter()
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        stop, peaks = threading.Event(), {}
        sampler = threading.Thread(target=sample, args=(proc, stop, peaks)) if have_psutil else None
        if sampler: sampler.start()
        stdout, stderr = proc.communicate()
        wall = time.perf_counter() - start
        stop.set()
        if sampler: sampler.join()
        manifest = json.loads((target / "manifest.json").read_text(encoding="utf-8"))
        data = rows(target)
        steps = sum(r["steps"] for r in data)
        r = {"workers": w, "exit_code": proc.returncode, "status": manifest["status"], "matches": len(data),
             "failed": sum(x["category"] == "failed" for x in data), "truncated": sum(x["category"] == "truncated" for x in data),
             "wall_seconds_process": round(wall, 2), "wall_seconds_evaluation": round(manifest.get("wall_seconds", 0), 2),
             "matches_per_second": round(len(data) / manifest["wall_seconds"], 3),
             "steps_per_second": round(steps / manifest["wall_seconds"], 1), "simulation_steps": steps}
        if have_psutil:
            r["cpu_utilisation_of_machine"] = round(peaks.get("cpu_seconds", 0) / wall / (os.cpu_count() or 1), 3)
            r["peak_rss_sum_mb"] = round(peaks.get("peak_rss_sum", 0) / 2**20, 1)
            r["processes_seen"] = peaks.get("processes")
        results.append(r)
    base = next((r for r in results if r.get("workers") == 1 and "skipped" not in r), None)
    for r in results:
        if base and "skipped" not in r:
            r["speedup_vs_1_worker"] = round(base["wall_seconds_evaluation"] / r["wall_seconds_evaluation"], 2)
            r["rows_identical_to_1_worker"] = rows(out / f"workers_{r['workers']}") == rows(out / "workers_1")
    report = {"platform": platform.platform(), "python": platform.python_version(), "processor": platform.processor(),
              "logical_cpus": os.cpu_count(), "config": Path(a.config).name, "psutil": have_psutil, "runs": results}
    (out / "benchmark.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
    print(json.dumps(report, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
