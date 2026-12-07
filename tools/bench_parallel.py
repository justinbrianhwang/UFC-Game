"""Measure ufc-eval throughput for several worker counts on this machine.

    python tools/bench_parallel.py --workers 1 2 4 8 --repeat 5 --out DIR [--config examples/parallel_benchmark.toml]

For every worker count the same configuration runs into a fresh directory; with --repeat N the whole set
is repeated N times, interleaved (1, 2, 4, 8, 1, 2, 4, 8, ...) so that slow drifts such as thermal limits
affect every worker count alike. Repetitions measure throughput only; they are not additional evaluation
samples (every repetition plays the same 128 matches). Reported per run:
wall-clock seconds, matches/s, simulation steps/s, speedup vs 1 worker, average CPU utilisation of the
process tree (sum of CPU time / wall time / logical CPUs) and peak resident memory (sum over the parent
and worker processes of their peak RSS, sampled every 0.2 s). It also checks that every run produced the
same rows as the first 1-worker run apart from timing fields, and reports mean, standard deviation, minimum
and maximum per worker count. On Linux and macOS the CPU time is also taken exactly from
``getrusage(RUSAGE_CHILDREN)`` (it includes short-lived worker processes that sampling can miss); "CPU
seconds per match" rising with the worker count means each process ran on a slower core (efficiency
cores, shared hyper-threads, thermal limits). Needs ``psutil`` (only for CPU/memory figures).
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import statistics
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
    p.add_argument("--repeat", type=int, default=1, help="repeat the whole set N times (interleaved)")
    a = p.parse_args(argv)
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    try:
        import psutil  # noqa: F401
        have_psutil = True
    except ImportError:
        have_psutil = False
    try:
        import resource
    except ImportError:                      # Windows
        resource = None
    results = []
    for rep in range(1, a.repeat + 1):
        for w in a.workers:
            if w > (os.cpu_count() or 1):
                if rep == 1: results.append({"workers": w, "skipped": f"only {os.cpu_count()} logical CPUs"})
                continue
            target = out / (f"workers_{w}" if a.repeat == 1 else f"rep{rep}_workers_{w}")
            cmd = [sys.executable, "-m", "ufc_env.evaluation", "run", a.config, "--out", str(target), "--workers", str(w)]
            before = resource.getrusage(resource.RUSAGE_CHILDREN) if resource else None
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
            r = {"repetition": rep, "workers": w, "directory": target.name, "exit_code": proc.returncode,
                 "status": manifest["status"], "matches": len(data),
                 "failed": sum(x["category"] == "failed" for x in data), "truncated": sum(x["category"] == "truncated" for x in data),
                 "wall_seconds_process": round(wall, 2), "wall_seconds_evaluation": round(manifest.get("wall_seconds", 0), 2),
                 "matches_per_second": round(len(data) / manifest["wall_seconds"], 3),
                 "steps_per_second": round(steps / manifest["wall_seconds"], 1), "simulation_steps": steps}
            if resource:
                after = resource.getrusage(resource.RUSAGE_CHILDREN)
                cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
                r["cpu_seconds_exact"] = round(cpu, 2)
                r["cpu_utilisation_of_machine"] = round(cpu / wall / (os.cpu_count() or 1), 3)
                r["cpu_seconds_per_match"] = round(cpu / max(1, len(data)), 3)
            elif have_psutil:
                r["cpu_utilisation_of_machine"] = round(peaks.get("cpu_seconds", 0) / wall / (os.cpu_count() or 1), 3)
                r["cpu_seconds_per_match"] = round(peaks.get("cpu_seconds", 0) / max(1, len(data)), 3)
            if have_psutil:
                r["cpu_utilisation_sampled"] = round(peaks.get("cpu_seconds", 0) / wall / (os.cpu_count() or 1), 3)
                r["peak_rss_sum_mb"] = round(peaks.get("peak_rss_sum", 0) / 2**20, 1)
                r["processes_seen"] = peaks.get("processes")
            if proc.returncode != 0: r["stderr_tail"] = stderr[-2000:]
            results.append(r)
            print(json.dumps(r), flush=True)
    measured = [r for r in results if "skipped" not in r]
    base = next((r for r in measured if r["workers"] == 1), None)
    reference = rows(out / base["directory"]) if base else None
    for r in measured:
        r["rows_identical_to_1_worker"] = reference is not None and rows(out / r["directory"]) == reference
    summary = []
    for w in a.workers:
        runs = [r for r in measured if r["workers"] == w]
        if not runs: continue
        entry = {"workers": w, "runs": len(runs), "all_rows_identical": all(r["rows_identical_to_1_worker"] for r in runs),
                 "failed_total": sum(r["failed"] for r in runs), "truncated_total": sum(r["truncated"] for r in runs),
                 "nonzero_exit": sum(r["exit_code"] != 0 for r in runs)}
        for key in ("wall_seconds_evaluation", "matches_per_second", "steps_per_second", "cpu_utilisation_of_machine",
                    "cpu_seconds_per_match", "peak_rss_sum_mb"):
            values = [r[key] for r in runs if key in r]
            if values:
                entry[key] = {"mean": round(statistics.fmean(values), 3),
                              "stdev": round(statistics.stdev(values), 3) if len(values) > 1 else None,
                              "min": min(values), "max": max(values)}
        summary.append(entry)
    one = next((e for e in summary if e["workers"] == 1), None)
    for e in summary:
        if one: e["speedup_of_means_vs_1_worker"] = round(one["wall_seconds_evaluation"]["mean"] / e["wall_seconds_evaluation"]["mean"], 2)
    report = {"platform": platform.platform(), "python": platform.python_version(), "processor": platform.processor(),
              "logical_cpus": os.cpu_count(), "config": Path(a.config).name, "psutil": have_psutil, "repeat": a.repeat,
              "cpu_time_source": "getrusage(RUSAGE_CHILDREN)" if resource else ("psutil sampling" if have_psutil else None),
              "summary": summary, "runs": results}
    (out / "benchmark.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
    print(json.dumps({"summary": summary}, indent=1))
    return 0 if all(e["all_rows_identical"] and not e["nonzero_exit"] for e in summary) else 1


if __name__ == "__main__":
    raise SystemExit(main())
