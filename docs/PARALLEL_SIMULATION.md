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

### Measured throughput

`tools/bench_parallel.py --workers 1 2 4 8` runs `examples/parallel_benchmark.toml` (128 full matches:
the scripted agent and the native AI at several levels, side-swapped) into fresh directories and compares
every row with the 1-worker run. Numbers depend on the machine; these are single runs, not averages.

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
