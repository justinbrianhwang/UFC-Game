# Parallel simulation and vectorized training

Two ways to use several CPU cores of your own computer: parallel **evaluation** (`ufc-eval run
--workers N`) and vectorized **training** (`examples/train_ppo_parallel.py --envs N`). Both use separate
processes; nothing is sent anywhere.

## Parallel evaluation

```bash
ufc-eval plan examples/parallel_benchmark.toml                       # 128 matches
ufc-eval run  examples/parallel_benchmark.toml --out runs/par4 --workers 4
```

- The schedule is computed once, before any worker starts, by the same function as without workers:
  ids, pair ids, gameplay ids, root and policy seeds, duplicate removal and trace selection do not depend
  on N. More workers never produce more samples.
- Each match builds its own agents and `MatchSession` from its scheduled seeds in whichever worker runs
  it, so execution order cannot change its result. Policy seeds stay with their agent when sides swap.
- Workers are started with the `spawn` method on every OS (portable; identical behaviour on Windows,
  Linux and macOS). At most `2 x N` matches are in flight; finished rows wait in a buffer of that size.
- Only the parent process writes `matches.jsonl`, `matches.csv` and `manifest.json`, in schedule order,
  flushing and fsyncing each row. Results of any N are identical to N = 1 except for the latency fields
  (verified: every row of every run compared, see below). Trace files are written by the worker that ran
  the match, one file per match.
- A worker process that dies (for example a native crash in a plug-in) breaks Python's pool; the runner
  restarts the pool and runs each affected match once more on its own, so only a match that really kills
  its process is recorded as `failed` ("Worker process terminated"). Exceptions inside a match are
  ordinary `failed` rows as before.
- Ctrl+C (or a `KeyboardInterrupt`) stops and joins the workers, writes the finished rows that continue
  the schedule without a gap, marks the manifest `interrupted` and writes the summary of what completed.
- Default `--workers 1`. N is capped at the number of logical CPUs; the runner never picks a larger
  number by itself. Memory grows with N (each worker is a Python process with the SDK loaded; see the
  measurements).
- Custom agent modules must be importable in the workers: run from the directory that contains them, or
  put them on `PYTHONPATH` (the parent's import path is passed on). When you call `run_evaluation(...,
  workers=N)` from your own script on Windows or macOS, protect the entry point with
  `if __name__ == "__main__":` (a requirement of the spawn start method; `ufc-eval` already does this).

### GPU policies and memory

Each worker loads its own copy of every agent for every match (agents never carry state between
matches). For a Torch policy on `cuda` that means one CUDA context and one model copy per worker process
(typically a few hundred MB of GPU memory each). Recommended: evaluate GPU policies with `--workers 1`,
or on `device = "cpu"` with several workers (small MLP policies are usually faster on the CPU for
single-observation inference). There is no automatic batching across matches; a shared inference
server is not part of this release.

### 2.4.0 release candidate: Legacy and advanced rules, state and image observations

`tools/bench_parallel.py --workers 1 2 4 8` on the 2.4.0 code (development wheel built from the final
code, Windows 11, Python 3.11.6, same i5-1235U laptop, no other workload started; power and thermal state
not controlled). Interleaved repetitions measure throughput only. Every run's rows were identical to the
first 1-worker run (apart from latency fields), with no failure and no non-zero exit.

- **Legacy, state**: `examples/parallel_benchmark.toml` (128 matches), 5 repetitions.
- **Advanced, state / RGB / multimodal**: 24 advanced-rules matches (fighters 6 and 7, Oliveira and Makhachev, vs
  McGregor (1); native AI on both sides: Easy vs Hard, Normal vs Hard, Easy vs Normal; two seeds, side
  swap; the observation mode only changes what is computed for the agents, not their decisions),
  `max_steps = 6000`; state 5 repetitions, RGB and multimodal 3 repetitions each (an RGB run takes over
  2 minutes with 1 worker). 20 of the 24 matches reach the 6,000-step limit (truncated); the configuration
  measures simulation and rendering cost, not fight outcomes.

Mean ± standard deviation of the repetitions:

| Configuration | workers | wall s | matches/s | steps/s | CPU s per match | peak memory MB | speed-up of means |
|---|---|---|---|---|---|---|---|
| Legacy, state | 1 | 55.2 ± 7.0 | 2.35 ± 0.27 | 5,257 ± 600 | 0.41 | 50 | 1.00 |
| Legacy, state | 2 | 44.2 ± 2.9 | 2.90 ± 0.19 | 6,506 ± 425 | 0.66 | 136 | 1.25 |
| Legacy, state | 4 | 39.4 ± 2.4 | 3.26 ± 0.20 | 7,299 ± 438 | 1.05 | 224 | 1.40 |
| Legacy, state | 8 | 34.3 ± 2.3 | 3.74 ± 0.26 | 8,386 ± 578 | 1.25 | 387 | 1.61 |
| Advanced, state | 1 | 38.1 ± 0.6 | 0.63 | 3,472 ± 53 | 1.57 | 49 | 1.00 |
| Advanced, state | 2 | 30.2 ± 0.4 | 0.79 | 4,378 ± 56 | 2.41 | 135 | 1.26 |
| Advanced, state | 4 | 25.1 ± 0.5 | 0.96 | 5,285 ± 108 | 3.63 | 221 | 1.52 |
| Advanced, state | 8 | 20.3 ± 0.5 | 1.18 | 6,519 ± 154 | 4.78 | 390 | 1.88 |
| Advanced, RGB 84x84 | 1 | 133.5 ± 0.6 | 0.18 | 992 ± 5 | 5.44 | 83 | 1.00 |
| Advanced, RGB 84x84 | 2 | 91.9 ± 0.6 | 0.26 | 1,441 ± 10 | 7.41 | 205 | 1.45 |
| Advanced, RGB 84x84 | 4 | 71.5 ± 0.8 | 0.34 | 1,852 ± 20 | 10.80 | 349 | 1.87 |
| Advanced, RGB 84x84 | 8 | 53.9 ± 0.5 | 0.45 | 2,456 ± 22 | 14.52 | 641 | 2.48 |
| Advanced, multimodal | 1 | 138.0 ± 8.9 | 0.18 | 962 ± 60 | 5.58 | 88 | 1.00 |
| Advanced, multimodal | 2 | 88.8 ± 0.4 | 0.27 | 1,491 ± 7 | 7.16 | 199 | 1.55 |
| Advanced, multimodal | 4 | 73.9 ± 1.1 | 0.33 | 1,793 ± 27 | 10.94 | 352 | 1.87 |
| Advanced, multimodal | 8 | 54.6 ± 0.5 | 0.44 | 2,426 ± 23 | 14.53 | 633 | 2.53 |

Reading these honestly:

- Scaling is weak on this laptop: 8 workers give 1.6x (Legacy) to 2.5x (image observations), not 8x. The
  CPU time per match rises 3x from 1 to 8 workers, i.e. each process runs much slower when more run at once
  (2 performance + 8 efficiency cores, shared turbo budget). The Legacy 1-worker result is better than the
  2.3.0 measurements below (55 s vs 65-204 s), so the 2.3.0 speed-ups were inflated by slow 1-worker runs.
- Rendering dominates image observations: with 1 worker an advanced step costs about 3.5x as much with RGB
  or multimodal observations as with state observations (992 vs 3,472 steps/s). Multimodal costs the same
  as RGB; the extra state vector is negligible. Image runs use about 1.7x the memory.
- The advanced rules themselves are slower per step than Legacy (3,472 vs 5,257 steps/s with 1 worker,
  different fighters and opponents, so only indicative).
- A desktop CPU or a native Linux installation was not measured.

Raw reports: `release/v2.4.0-work/results/phase8/perf/` (local, not in the repository).

### Repeated measurements (2.3.0 final build)

`tools/bench_parallel.py --workers 1 2 4 8 --repeat 5` with the final 2.3.0 wheels (commit `89e153d`):
the same 128-match configuration, 5 repetitions per worker count, interleaved (1, 2, 4, 8, 1, 2, ...). The
repetitions measure throughput only; they are not additional evaluation samples (every run plays the same
128 matches, 286,792 simulation steps). No run was excluded. Same laptop as below (i5-1235U), Docker
Desktop stopped, no other workload started; the laptop's power and thermal state were not controlled.

**Windows 11**, Python 3.11.6, final cp311 wheel. Mean ± standard deviation [min - max] of 5 runs; CPU
time from psutil sampling of the process tree.

| workers | wall s | matches/s | steps/s | CPU utilisation of the machine | CPU s per match | peak memory MB (max) | speed-up of means | per-repetition speed-up (median) |
|---|---|---|---|---|---|---|---|---|
| 1 | 151.5 ± 68.6 [65.0 - 204.4] | 1.06 ± 0.61 | 2,382 ± 1,376 | 7.8 % | 1.13 ± 0.51 | 61 | 1.00 | - |
| 2 | 69.6 ± 16.2 [46.5 - 83.4] | 1.94 ± 0.53 | 4,339 ± 1,179 | 15.4 % | 1.05 ± 0.25 | 147 | 2.18 | 1.40 - 2.55 (2.40) |
| 4 | 44.8 ± 10.3 [38.0 - 63.0] | 2.96 ± 0.54 | 6,624 ± 1,202 | 27.8 % | 1.24 ± 0.22 | 231 | 3.38 | 1.71 - 5.14 (3.18) |
| 8 | 40.9 ± 6.8 [32.9 - 48.7] | 3.20 ± 0.55 | 7,171 ± 1,233 | 40.7 % | 1.66 ± 0.11 | 399 | 3.70 | 1.87 - 4.77 (4.11) |

The 1-worker runs fell into two groups: about 200 s in repetitions 1-3 and 65-89 s in repetitions 4-5,
with 1.48 vs 0.49-0.67 CPU seconds per match. The same work took about three times the CPU time, i.e. the
single process ran on a slower core or at a lower clock (on this CPU most likely an efficiency core or a
power-saving state chosen by Windows); it was not waiting. Speed-ups computed against those slow runs are
therefore inflated; the per-repetition ranges show the spread. The first candidate's single runs (below)
had 70.3 s for 1 worker, inside this range.

**Ubuntu 24.04 under WSL2**, Python 3.12.3, final manylinux cp312 wheel. CPU time exact
(`getrusage(RUSAGE_CHILDREN)`, includes every worker process).

| workers | wall s | matches/s | steps/s | CPU utilisation of the machine | CPU s per match | peak memory MB (max) | speed-up of means | per-repetition speed-up (median) |
|---|---|---|---|---|---|---|---|---|
| 1 | 99.5 ± 8.6 [87.0 - 109.4] | 1.30 ± 0.12 | 2,901 ± 261 | 3.9 % | 0.37 ± 0.04 | 45 | 1.00 | - |
| 2 | 59.1 ± 4.4 [54.9 - 64.8] | 2.18 ± 0.16 | 4,874 ± 355 | 10.0 % | 0.57 ± 0.18 | 144 | 1.68 | 1.57 - 1.79 (1.69) |
| 4 | 54.2 ± 1.9 [52.9 - 57.4] | 2.36 ± 0.08 | 5,293 ± 179 | 15.6 % | 0.81 ± 0.21 | 230 | 1.83 | 1.62 - 2.07 (1.90) |
| 8 | 54.3 ± 7.1 [45.7 - 64.1] | 2.39 ± 0.31 | 5,348 ± 687 | 19.2 % | 0.98 ± 0.18 | 404 | 1.83 | 1.49 - 2.27 (1.98) |

All 40 runs completed 128/128 matches with no failure, truncation or non-zero exit, and every run's rows
equal the first 1-worker run apart from the latency fields.

**Why WSL2 scales unevenly** (measured indicators; the cause is likely but not proven):

- The CPU time needed per match grows with the worker count, from 0.37 s (1 worker) to 0.81 s (4) and 0.98 s
  (8). Each worker process runs 2-3 times slower than a single process, so the extra processes add little.
- With 8 workers the processes received only 0.192 x 12 = about 2.3 CPUs on average over the run, although
  8 runnable processes existed. The same code on Windows reached about 4.9 CPUs with 8 workers. The WSL2
  virtual machine's vCPUs do not get a full physical core each.
- A single process pinned to each vCPU in turn (`taskset`, 16 matches, twice per vCPU) ran at 1,971 -
  3,627 steps/s, and the same vCPU differed by up to 36 % between the two passes (vCPU 1: 2,668 and 3,627).
  The vCPUs have no fixed speed: Hyper-V places them on whichever host core is free, and this laptop CPU
  has 2 performance cores with hyper-threading (4 threads, faster) and 8 efficiency cores (slower), shared
  with Windows itself.
- So in WSL2 more workers mostly means more processes sharing the same few fast host threads plus slower
  efficiency cores; beyond 2 workers the gain is small and varies between runs. A native Linux installation
  or a desktop CPU with uniform cores was not measured; numbers there may differ substantially.

### Measured throughput (first release candidate, single runs)

`tools/bench_parallel.py --workers 1 2 4 8` runs `examples/parallel_benchmark.toml` (128 full matches:
the scripted agent and the native AI at several levels, side-swapped) into fresh directories and compares
every row with the 1-worker run. Numbers depend on the machine; these are single runs, not averages. They
are kept as measured for the first candidate (code `823b903`); the repeated measurements above supersede
them.

Machine: laptop with an Intel Core i5-1235U (2 performance + 8 efficiency cores, 12 logical CPUs) and
31.7 GB RAM. Windows 11 with Python 3.11.6 and the release wheel; Ubuntu 24.04 under WSL2 on the same
laptop with Python 3.12.3 and the Linux wheel. Single runs on an otherwise idle machine.

| OS | workers | wall s | matches/s | simulation steps/s | speed-up | CPU utilisation | peak memory (MB) | failed / truncated | rows equal to 1 worker |
|---|---|---|---|---|---|---|---|---|---|
| Windows 11 | 1 | 70.3 | 1.82 | 4,077 | 1.00 | 7.7 % | 50 | 0 / 0 | - |
| Windows 11 | 2 | 57.5 | 2.23 | 4,984 | 1.22 | 15.4 % | 148 | 0 / 0 | yes |
| Windows 11 | 4 | 35.8 | 3.58 | 8,016 | 1.97 | 29.0 % | 230 | 0 / 0 | yes |
| Windows 11 | 8 | 28.7 | 4.47 | 10,009 | 2.46 | 50.1 % | 389 | 0 / 0 | yes |
| Ubuntu 24.04 (WSL2) | 1 | 104.4 | 1.23 | 2,747 | 1.00 | (3.0 %) | 47 | 0 / 0 | - |
| Ubuntu 24.04 (WSL2) | 2 | 48.5 | 2.64 | 5,910 | 2.15 | (11.0 %) | 143 | 0 / 0 | yes |
| Ubuntu 24.04 (WSL2) | 4 | 52.4 | 2.44 | 5,470 | 1.99 | (13.1 %) | 229 | 0 / 0 | yes |
| Ubuntu 24.04 (WSL2) | 8 | 47.1 | 2.72 | 6,096 | 2.22 | (21.5 %) | 402 | 0 / 0 | yes |

All 8 runs completed 128 of 128 matches. The CPU figures in parentheses are probably too low: the sampler
inside the WSL2 virtual machine missed short-lived processes, and the WSL2 numbers (4 workers slower than
2) reflect how the virtual machine is scheduled on this laptop. They are reported as measured, not
adjusted. A native Linux machine or a desktop CPU was not measured.

CPU utilisation is the CPU time of the evaluation process tree divided by wall time and by the number of
logical CPUs. Peak memory is the sum of the peak resident set sizes of the parent and worker processes.
Speed-up is limited by the per-match Python agent overhead, process start-up and, on the laptop CPU, by
its mix of performance and efficiency cores and thermal limits.

## Vectorized PPO training

```bash
python examples/train_ppo_parallel.py --envs 4 --device cpu --timesteps 10000 --out runs/ppo_parallel
```

- `--vec subproc` (default): each environment in its own spawn-started process; `--vec dummy`: all in one
  process (useful for debugging).
- Seeding: environment i is reset first with seed `seed * 1000 + i` and then draws its next episode seeds
  from its own seeded generator, so the streams are independent and the run is reproducible for the same
  seed, number of environments and library versions. All episode seeds are recorded in the report and
  checked to stay outside the held-out test range 20000..29999.
- Terminal and truncated transitions: Stable-Baselines3 keeps the final observation of each episode in
  `info["terminal_observation"]` and marks budget truncation with `TimeLimit.truncated`; PPO bootstraps
  truncated episodes. The automatic reset carries no reward (tested with Gymnasium's `SyncVectorEnv`:
  every episode's summed reward and final observation equal those of the same episode played alone).
- `--device cpu | cuda | cuda:N` (no silent fallback). Environments always run on the CPU.
- Afterwards the model is saved with its manifest, reloaded with `SB3PolicyAgent` (prediction compared),
  and evaluated on held-out seeds with the ordinary runner (`--eval-workers N` for parallel evaluation).
- Checkpoints are ordinary SB3 PPO checkpoints with the same observation/action spaces as before; v2.2.x
  checkpoints keep working.

Measured on the Windows laptop above (Python 3.11.6, torch 2.15.0 CPU, Stable-Baselines3 2.9.2), one run
each, `--timesteps 10000` (10,240 actual: whole rollouts), `--n-steps 256`:

| environments | vectorization | training wall s | environment steps/s | completed training episodes | evaluation |
|---|---|---|---|---|---|
| 4 | `SubprocVecEnv` (spawn) | 8.0 | 1,278 | 0 (10,240 steps / 4 = 2,560 per environment, shorter than a fight) | 4 / 4 matches complete |
| 1 | `SubprocVecEnv` (spawn) | 21.6 | 474 | 2 natural | 4 / 4 matches complete |

Both runs saved the model and manifest, reloaded it with `SB3PolicyAgent` (prediction compared) and
evaluated it on held-out seeds 20000/20001 with both sides; the 4-environment run evaluated with
`--eval-workers 2`. The automated tests also train with `--vec dummy` and `--vec subproc` (2
environments) on Windows and Ubuntu.

This is an infrastructure check, not a tuned agent; a 10,000-step run does not produce a strong policy.
