# SDK verification record

This record separates test cases, C++ checks, simulation bouts, training timesteps,
and replay steps, and states for every release what was executed, mocked, configured or not run.
Newest release first; the v2.2.0 and v2.2.1 sections are historical records and are kept unchanged.

## v2.4.0 release candidate verification

Published as the [v2.4.0 release](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.4.0) from
these verified files. Before publication the README text in the Windows game archive and in the example-results
archive lost the words "release candidate" and the example archive gained `LICENSE` and `NOTICE`; every other
member is byte-identical. The Ubuntu source package was rebuilt from the tagged commit (documentation
changes only). Code commit `bfa9ece`; the sdist and all six wheels are built
from `1a2025e` (the same code plus documentation), the Windows game from `6200e10` (identical game,
C++ and asset sources; only `pyproject.toml` and documentation changed afterwards, checked with
`git diff`). Same laptop as for 2.3.0 (Intel Core i5-1235U, 2 performance + 8 efficiency cores, 12 logical
CPUs, 31.7 GB RAM, Intel Iris Xe, no NVIDIA GPU): Windows 11 (build 26300), Ubuntu 24.04 under WSL2 with
WSLg, Docker Desktop (Docker Engine 29.10.1) for the official manylinux image. Everything below is an
execution unless marked otherwise. Raw reports: `release/v2.4.0-work/results/phase8/` (local); a sanitized
selection is in the example-results archive of the release.

Found and fixed during this verification: the sdist did not contain `examples/fighters/*.json`, so the
custom-fighter tests failed when run from the sdist (3 failures in the first cibuildwheel run); the two
example definitions are now part of the sdist (`bfa9ece`) and the wheels were rebuilt.

### Builds

| Artifact | Built on | From | Toolchain |
|---|---|---|---|
| `ufc_env-2.4.0.tar.gz` (sdist, 151 files) | Windows | `git archive 1a2025e` | scikit-build-core 1.1.2 via the in-tree backend |
| wheels cp311 / cp312 / cp313 `win_amd64` | Windows, cibuildwheel 4.3.5 (`delvewheel` bundles `msvcp140.dll`) | the sdist | MSVC 19.50.35723; CPython 3.11.9 / 3.12.10 / 3.13.17 (nuget). The `DELVEWHEEL` diagnostic file (local build paths) was removed with `wheel unpack` / `wheel pack`; every other file is byte-identical (compared) |
| wheels cp311 / cp312 / cp313 `manylinux_2_27_x86_64.manylinux_2_28_x86_64` | official `quay.io/pypa/manylinux_2_28_x86_64` image (digest `sha256:e0adf185...`), cibuildwheel 4.3.5 in Docker | the sdist | GCC 14.2.1 (gcc-toolset-14), `auditwheel repair --plat manylinux_2_28_x86_64` |
| game `UFC_Championship.exe`, `tools/trace_verify.exe` | Windows, fresh build directory | `git archive 6200e10` + raylib 5.5 source | MSVC 19.44 (Visual Studio 2022), static runtime |
| Ubuntu game package | WSL2 Ubuntu 24.04 | `git archive` + raylib 5.5 source | built by `run.sh` from a fresh extract, GCC 13.3 |

auditwheel: the extension needs nothing newer than GLIBC_2.27 / GLIBCXX_3.4.21 and links only
`libstdc++.so.6`, `libm.so.6`, `libgcc_s.so.1`, `libc.so.6` (unchanged from 2.3.0).

### Automated tests (execution)

| Suite | Where | Result |
|---|---|---|
| C++ `logic_tests` (Legacy rules) | Windows MSVC, release game build | 562,665 checks, 0 failures |
| C++ `advanced_tests` (advanced rules, commentary, finishing replay) | same | 7,004,649 checks, 0 failures |
| C++ `logic_tests` / `advanced_tests` | Ubuntu, GCC, built from the extracted Ubuntu package | 562,665 / 7,004,649 checks, 0 failures |
| pytest via cibuildwheel (`-m "not train" -W error`, tests of the unpacked sdist) | each of the 6 wheels (Windows; manylinux in the image) | 191 passed, 3 skipped (needs `examples/benchmark_reference.toml`; needs torch; needs `tools/`), 8 deselected - each |
| same suite from the test kit, fresh venv per wheel | Windows, Python 3.11.6 / 3.12.16 / 3.13.0, final (repacked) wheels | 193 passed, 1 skipped (needs torch), 12 deselected - each |
| same suite, container **without any network** (`docker run --network none`), AlmaLinux 8.10 / glibc 2.28 | manylinux cp311 / cp312 / cp313 | 193 passed, 1 skipped, 12 deselected - each |
| same suite, fresh venv | Ubuntu 24.04 (WSL2), Python 3.12.3, manylinux cp312 | 193 passed, 1 skipped, 12 deselected (`UFC_TRACE_VERIFY` = the Ubuntu `trace_verify`) |
| **full suite including training** (`train` marker: all zoo families, self-play, PPO, BC), `UFC_TRACE_VERIFY` = the packaged `trace_verify.exe` | Windows, Python 3.11.6, final cp311 wheel, torch 2.15.0+cpu, SB3 / sb3-contrib 2.9.2 | **206 passed, 0 skipped** |
| full suite, **oldest allowed versions** (numpy 1.24.4, gymnasium 1.0.0, PettingZoo 1.24.0, SB3 / sb3-contrib 2.4.0, torch 2.0.1+cpu) | Windows, Python 3.11.6, final cp311 wheel | 206 passed (2 torch 2.0.1 warnings: a non-boolean attention mask is converted, `TypedStorage` deprecation) |
| full suite on the development build before packaging | Windows, Python 3.11.6 | 206 passed in 741.6 s |

"Test kit": the repository's `python/tests`, `examples/`, `tools/` and `docs/spec/` only, without the package
source, so `ufc_env` is always the installed wheel. A first kit run without `docs/spec/` failed the
machine-readable specification test (it compares against those files); the test is correct.

Nothing in these suites is mocked except where a test says so in its name (fake policies for the
league / benchmark plumbing, an injected worker crash). The CUDA test runs the real "requested but unavailable"
path (no GPU here) and expects `DeviceUnavailable`, never a fallback to the CPU.

### Official environment checkers (execution, `tools/env_checkers.py`)

Gymnasium `check_env` for both sides, PettingZoo `parallel_api_test` and `parallel_seed_test`, for Legacy and
advanced rules with state, RGB, multimodal and semantic observations: **32 / 32 passed, no warnings**
(development build, gymnasium 1.4.0, PettingZoo 1.28.0); repeated with the final cp312 manylinux wheel in
the network-less container: 32 / 32.

### Simulation equivalence across interfaces (execution, `tools/cross_interface_check.py`)

One seeded random policy per side (sticky grappling holds, feints and stance switches for the advanced
rules) plays a reference match through `MatchSession` with state observations; the recorded action
sequence is then replayed open-loop through every other interface, and per-step state hashes, rewards,
events, the final category, result and statistics are compared.

| Interface | Legacy | Advanced |
|---|---|---|
| `MatchSession` with RGB observations | identical | identical |
| `MatchSession` with multimodal observations | identical | identical |
| PettingZoo parallel environment | identical | identical |
| local TCP server + Python client (simultaneous actions, server trace verified) | identical | identical |
| TCP with an attached viewer requesting `observe` and frames | identical | identical |
| C++ `trace_verify` on the recorded trace | identical | identical |
| the graphical game hosting the match (`--live`), closed through its window | identical | identical |

Seeds 0, 11, 13, 17: Legacy 4 x 11,760 steps (decisions); advanced 3,477 / 2,464 / 5,663 / 5,380 steps
(knockouts), covering all five ground positions, choke and armbar. Executed twice on Windows: with the
development build, and with the final cp311 wheel together with the packaged game and `trace_verify.exe`
(two different compiler versions, MSVC 19.50 and 19.44) - **all identical** both times. On Linux the
final cp312 wheel in the network-less container (5 interfaces, seeds 11 / 12 / 13): all identical; and on
Ubuntu 24.04 with the game built from the Ubuntu package: all identical with all 7 paths (seeds 0 and 11, Legacy and advanced). Floats received over TCP are
compared after float32 rounding (the protocol sends float32 values with 9 significant digits, an exact
round trip), and the live statistics are the documented 24-field subset of the 30 native fields.

**Across platforms and compilers:** the 16 traces recorded on Windows in the final run (8 reference matches
and the 8 matches hosted by the packaged game, Legacy and advanced) were verified by the `trace_verify`
built with GCC 13.3 on Ubuntu from the Ubuntu package: 16 / 16 verified at every step, with the same final
hashes, winners and methods. The advanced step counts on Ubuntu and in the Linux container equal those on
Windows for the shared seeds.

### Backward compatibility (execution, final cp311 wheel; inputs hashed before and after, unchanged)

- v2.2.0 example traces 5 / 5 verify; all **384** unique configurations of the corrected v2.2.1 reference
  benchmark identical; the v2.2.0 PPO checkpoint reproduces 6 / 6 evaluation matches.
- Live protocol 1 clients, Legacy sessions, parallel evaluation and the v2.3.0 server-hardening tests are in
  the suites above (all passed).
- Player profiles: a profile written by the v2.3.0 code loads in 2.4.0 and is written back byte for byte;
  2.4.0 writes identical bytes; v2.3.0 reads a 2.4.0 profile and ignores the new settings.
- An advanced-ruleset zoo checkpoint is refused in a Legacy match before it acts (test); the registry's
  compatibility check is ruleset-aware and the manifest hash must match the checkpoint.

### AI research workflows (execution, smoke scale)

- `ufc-zoo smoke`: all 8 families trained (1,024 interactions; BC 4 trajectories), parameters changed,
  saved, reloaded with identical predictions, two complete evaluation matches each
  ([MODEL_ZOO.md](MODEL_ZOO.md#release-candidate-rerun-240-verification)). Tests check that a recurrent (LSTM)
  policy starts fresh every episode (same seed after another episode -> the same actions), the transformer
  history buffer's padding and reset, and that behaviour-cloning splits never share a trajectory.
- `ufc-selfplay`: 6,144 timesteps, 7 snapshots, PFSP pool of 3 frozen opponents; the frozen checkpoint files
  were hashed before and after (unchanged); held-out league of 24 natural bouts.
- `ufc-league`: a round robin and a knockout with native Easy, the rule-based baseline, PPO MLP and PPO
  Transformer (smoke checkpoints); Elo in schedule order.
- `ufc-bench`: clean, unseen seeds, unseen fighters, state noise + dropout, observation delay, opponent
  switch with exact pre-switch segments and a no-switch control, and a multimodal-policy condition; 85 rows,
  every trace recorded.
- `tools/research_validation.py` recomputed every count, win rate, Wilson interval, finish method,
  duration, grappling total and rate from the rows, re-simulated every trace and compared its final state
  with the row, recomputed league standings, head-to-head counts and Elo, and checked the dashboard's
  W / D / L and win-rate text: **all agree** for the benchmark, both leagues and the self-play league.
- Custom fighters: `ufc-eval` with the two example fighters referenced by id, 8 advanced matches with the
  final wheel, all traces verified (they carry the definitions).

These are infrastructure checks: no policy here is a trained competitor and no algorithm comparison is
made. No large-scale training was run.

### Real processes (execution, not mocked)

| Check | Windows 11 (packaged game) | Ubuntu 24.04 WSLg (game built from the package) |
|---|---|---|
| replay exit codes 0 / 2 / 3 / 4 and ordinary close, directly and through `ufc-watch --wait` | all pass | all pass |
| live viewer: Python agent vs native Hard, identical to the headless server; 1.5 s policy delay freezes the simulation; trace verifies; window closed mid-match -> exit 0, partial trace verifies | all pass | all pass |
| scripted graphical tour (`--capture`, `--no-photos`, custom fighters folder): advanced exhibition, versus through the real control translation, tournament, championship, records, finishing replay (verified re-simulation; one played to the end, one skipped), tactical analysis, custom fighter select and bout | exit 0, 54 frames; highlight lines `verified re-simulation` | not run |
| `tools/live_stress.py --ruleset advanced`: 16 recording advanced sessions with 84x84 frames, 20,000 malformed requests, 60-connection flood, an oversized request | 16/16 traces verify; 29,992 steps; 142 frames; 20,000 answered; 14 accepted / 46 refused; `message_too_large` and connection closed; 17th session `limit`; server tree 42.6 / 103.3 / 43.8 MB (start / peak / end) | not run |
| `tools/soak_check.py`: 2,000 advanced resets x 60 steps, 300 multimodal resets, 50 full native matches, reset reuse vs a fresh session (20 seeds) | no memory growth after warm-up (41.6 MB flat; multimodal 51.6 MB; full matches 53.0 MB); 0 / 20 different; 50 / 50 natural | not run |

The finishing replay cannot change the result or the records by construction: it runs on separate `Match`
objects rebuilt from the recorded update stream and is shown only if that re-simulation reproduces the real
final state hash; the real match is not touched and records are written from the real result.
`advanced_tests` checks that the recorded stream re-simulates exactly (Legacy and advanced, 3 seeds each,
irregular frame times); in the real game the capture played one replay to the end and skipped another.

### Offline operation (execution)

- Windows, final cp311 wheel: `tools/offline_check.py --with-training` (Python audit hook in every
  process): all steps pass, zero refused attempts.
- Linux, OS level: cp311 / cp312 / cp313 in a container started with `--network none` (a connection to an
  outside address failed with `ENETUNREACH`): install from a local wheel directory, first match (KO after
  2,512 steps, as in every release since 2.2.0, trace verified), `offline_check.py` (zero refused
  attempts), `ufc-eval init / run --workers 2`, the test suite, the environment checkers and the
  cross-interface check.
- No model or dataset is downloaded by any workflow; every zoo family starts from random weights.

### Measurements

Throughput (Legacy / advanced, state / RGB / multimodal, 1-8 workers, repeated):
[PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md#240-release-candidate-legacy-and-advanced-rules-state-and-image-observations).
Inference latency and memory per zoo family: [MODEL_ZOO.md](MODEL_ZOO.md#release-candidate-rerun-240-verification).
Unfavourable results are reported there as measured: weak parallel scaling on this laptop (1.6x - 2.5x with
8 workers), image observations about 3.5x slower per step than state observations. The release candidate
also reported image-input training as not bit-reproducible between two CPU runs; a later investigation
showed that the two runs drew different art (the renderer found `./assets` in one working directory only)
with different builds, and both were reproduced exactly
([MODEL_ZOO.md](MODEL_ZOO.md#training-reproducibility-with-image-inputs)).

### Not executed

- macOS builds and tests (no macOS machine; the free GitHub runners were not used for 2.4.0). No macOS game.
- Any CUDA run: no NVIDIA GPU. Only the "CUDA requested but unavailable" error path is tested.
- The GitHub Actions workflow (not triggered; no remote action was taken for this release candidate).
- OS-level network isolation on Windows.
- Human keyboard / gamepad playtesting (out of scope; the game was driven by scripted input only).
- Native Linux (outside WSL2) and desktop CPUs for the performance measurements.

## v2.3.0 release checks

Checks run right before publication, on the files in the final release directory (built from `89e153d`).

| Check | Where | Result |
|---|---|---|
| SHA-256 of all release files against `SHA256SUMS.txt` | Windows | all OK |
| versions: `pyproject.toml`, `include/Version.h` (`kEngineVersion`), `ufc_env.__version__`, file names | Windows | all 2.3.0 |
| commits after `89e153d` | `git diff --stat` | documentation and `.github/workflows/wheels.yml` only; no source, build or test change |
| pytest full suite (with SB3 training), **oldest allowed versions**: numpy 1.24.4, gymnasium 1.0.0, pettingzoo 1.24.0, stable-baselines3 2.4.0, torch 2.0.1+cpu; Python 3.11.6; final `cp311-win_amd64` release wheel in a new venv; `UFC_TRACE_VERIFY` = the release's `trace_verify.exe` | Windows | **131 passed**. A first attempt reported 1 failure because the variable was set to `1` instead of a path to the tool (a mistake in the command, not in the package); rerun with the tool path |
| GitHub Actions `sdk-wheels`, free standard runners, run 47751038185 (commit `e321351`; same source as `89e153d`) | `windows-2025` | sdist and 3 wheels built; 124 passed / 2 skipped per wheel (cp311, cp312, cp313) |
| same run | `ubuntu-24.04`, manylinux_2_28 container | 3 wheels built and repaired; 124 passed / 2 skipped per wheel |
| same run | `macos-15-intel` (x86_64) | cp311 wheel built; **1 failed**, 123 passed, 2 skipped: `test_low_level_trace_snapshot_float_bits_and_readonly_observation` (`RuntimeError: Invalid numeric field` while reading a trace back). cp312 / cp313 not reached |
| same run | `macos-15` (arm64) | cp311 wheel built; **3 failed**, 121 passed, 2 skipped: the same parsing error; `test_natural_win_single_terminal_reward_and_damage` (terminal reward 0.9999999999999999 instead of 1.0); `test_trace_replay_and_native_fixture` (the bundled native trace does not verify). cp312 / cp313 not reached |
| `macos-smoke` (fresh venv, first match, offline workflow, 2-worker evaluation) | macOS | skipped by the workflow because the macOS wheel jobs failed. The same script passed in WSL2 Ubuntu with the manylinux cp312 wheel before the run |

Consequence: macOS is **not supported** in 2.3.0 and no macOS wheel is released. Likely causes (not
confirmed on a Mac): libc++'s `operator>>` for floating-point text rejects values that libstdc++ and MSVC
accept, and on arm64 the compiler may fuse multiply-adds (FMA), which changes results in the last bits so
x86-64 traces do not verify. Both are follow-up work.

## v2.3.0 final verification

Local release candidate, **not published**. Code commit `89e153d`: the sdist, all six wheels and both game
packages are built from it (later commits change only documentation). This section supersedes the
"release candidate verification" section below for 2.3.0; that section is kept unchanged as the record of
the first candidate. Same laptop (Intel Core i5-1235U, 2 performance + 8 efficiency cores, 12 logical CPUs,
31.7 GB RAM): Windows 11 (build 26300), Ubuntu 24.04 under WSL2 with WSLg, and Docker Desktop (Docker
Engine 29.10.1, Linux containers) for the official manylinux image. No GPU with CUDA (Intel Iris Xe only).

Behaviour changes since the first candidate, each with a regression test: live trace files never replace
an existing file and steps after an earlier `save_trace` are kept; live server option bounds and
connection-flood handling; `ufc-eval export` no longer treats a parenthesised compiler version in the build
id as a path (found by the manylinux tests); music files without the author's account metadata.

### Builds

| Artifact | Built on | From | Toolchain |
|---|---|---|---|
| `ufc_env-2.3.0.tar.gz` (sdist) | Windows | `89e153d` | scikit-build-core 1.1.2 via the in-tree backend |
| wheels cp311 / cp312 / cp313 `win_amd64` | Windows, cibuildwheel 4.3.5 (`delvewheel repair` bundles `msvcp140.dll`) | the sdist | MSVC 19.50 (toolset 14.50); CPython 3.11.9 / 3.12.10 / 3.13.17 (nuget). Afterwards the `DELVEWHEEL` diagnostic file (it contained local build paths with the user name) was removed with `wheel unpack` / `wheel pack`; all other files byte-identical; the resulting wheels were re-tested (below) |
| wheels cp311 / cp312 / cp313 `manylinux_2_27_x86_64.manylinux_2_28_x86_64` | official `quay.io/pypa/manylinux_2_28_x86_64` image (digest `sha256:e0adf185...`), cibuildwheel 4.3.5 in Docker | the sdist | GCC 14.2.1 (gcc-toolset-14), `auditwheel repair --plat manylinux_2_28_x86_64` |
| game `UFC_Championship.exe`, `trace_verify.exe` | Windows, fresh build directory | `git archive 89e153d` | MSVC 19.50, static runtime |
| Ubuntu game package | WSL2 Ubuntu 24.04 | `git archive 89e153d` + raylib 5.5 source | built by `run.sh` from a fresh extract, GCC 13.3 |

auditwheel tagged the Linux wheels `manylinux_2_27_x86_64.manylinux_2_28_x86_64`: the extension's highest
versioned symbols are GLIBC_2.27 and GLIBCXX_3.4.21 / CXXABI_1.3.11, and it links only `libstdc++.so.6`,
`libm.so.6`, `libgcc_s.so.1` and `libc.so.6` (`ldd` and `auditwheel show` in the image).

Not built: macOS wheels (no macOS machine; configured for the free `macos-15-intel` and `macos-15`
runners, never run).

### Automated tests (execution)

| Suite | Where | Result |
|---|---|---|
| C++ `logic_tests` (43 groups) | Windows MSVC, built from `git archive 89e153d` | 562,664 checks, 0 failures |
| C++ `logic_tests` | Ubuntu GCC 13.3, built from the extracted Ubuntu game package | 562,664 checks, 0 failures |
| pytest via cibuildwheel (`-m "not train" -W error`, fresh venv per wheel, tests of the unpacked sdist) | each of the 6 wheels: Windows cp311/312/313, manylinux cp311/312/313 (in the image) | 124 passed, 2 skipped (needs torch; needs `examples/`), 1 deselected - each |
| pytest, wheel installed in a fresh venv, **container without any network** (`docker run --network none`), AlmaLinux 8.10 / glibc 2.28 (the manylinux image's own CPython) | manylinux cp311 / cp312 / cp313 | 125 passed, 1 skipped (needs torch), 5 deselected - each |
| same suite, fresh venvs | Ubuntu 24.04 (WSL2), Python 3.11 / 3.12, manylinux wheels | 125 passed, 1 skipped, 5 deselected - each |
| same suite, fresh venvs, the released Windows wheels (after removing the `DELVEWHEEL` file) | Windows, Python 3.11.6 / 3.12.10 / 3.13.17 | 125 passed, 1 skipped, 5 deselected - each |
| full suite with SB3 training | Windows, Python 3.11.6, torch 2.15.0 CPU, SB3 2.9.2, final cp311 wheel (fresh venv); `UFC_TRACE_VERIFY` set | 131 passed |
| full suite with SB3 training | Ubuntu 24.04, Python 3.12.3, torch 2.15.0 CPU, SB3 2.9.2, final manylinux cp312 wheel | 131 passed |

"tests of the kit": the repository's `python/tests`, `examples/` and `tools/` only, without the package
source, so `ufc_env` is always the installed wheel. The oldest-allowed-versions run (torch 2.0.1, SB3 2.4.0,
gymnasium 1.0.0, pettingzoo 1.24.0, numpy 1.26.4) was executed for the first candidate (below); for the final
wheel it was repeated with numpy 1.24.4 (see "v2.3.0 release checks").

New tests since the first candidate (`test_live_hardening.py` and additions to the 2.2.2 / 2.3.0 files):
a reply lost after processing and resent on a new connection (applied once, the resend returns the cached
transition, the same step with another action is `stale_step`); a different action for the same step while
waiting (`conflict`, the first one is applied); two clients submitting simultaneously for 300 steps (same
step ids and hashes on both); tokens of another session, of a closed session and of a session removed after
the reattach timeout; error messages, `sessions` and `observe` never contain tokens; tokens absent from the
`ufc-server` output, from trace files and from an export; the session limit and its release; option bounds;
a 60-connection flood (16 served, 44 refused, then normal service); 5,000 malformed requests on one
connection while another client keeps playing; trace files never overwritten across two servers, and late
steps kept after `save_trace`; dashboard and registry with HTML/script injection in model names, agent
names and metadata (no element or event-handler attribute from user text); build ids of the manylinux,
Apple clang, LLVM, Ubuntu GCC and MSVC shape survive `export`.

### Real processes (execution, not mocked)

| Check | Windows 11 (final exe) | Ubuntu 24.04 WSLg (final package, built from a fresh extract) |
|---|---|---|
| replay exit codes 0 / 2 / 3 / 4 and ordinary close 0, directly and through `ufc-watch --wait` (window closed with a normal close request, never killed) | all pass | all pass (the trace is the Windows-recorded live match: cross-platform replay verified) |
| live viewer: Python agent vs native Hard in the window, 4,431-step match | identical to the headless server; trace verifies | same |
| 1.5 s policy delay at step 600 | step 600 and fight clock 7.99996 s unchanged | same |
| window closed mid-match | game exits 0; 300-step partial trace verifies and equals the client's steps | same |
| `tools/live_stress.py`: 16 recording sessions played to the end in parallel + 20,000 malformed requests + 60-connection flood, `ufc-server` as a separate process | 16/16 traces verify; 20,000/20,000 malformed requests answered; 17th session `limit`; no token in output or traces; server process tree 42.1 MB at start, 45.1 MB peak, 43.0 MB at the end | same checks pass; 39.0 / 41.6 / 40.1 MB |

### Vectorized training (execution)

- `tools/vec_autoreset_check.py` (SB3 `SubprocVecEnv`, 4 environments, two with a 1,500-step budget, fixed
  observation-independent actions vs native Hard): 8 finished episodes, 5 natural and 3 time-limit
  truncations; every episode equals its single-environment replay from the recorded seed in rewards (no
  reward added or repeated by the automatic reset), length, terminated/truncated flags and
  `terminal_observation`; `TimeLimit.truncated` set exactly for the truncations; the 4 observations returned
  with a done flag equal a fresh reset with the next episode seed; all episode seeds unique and outside the
  held-out range. Identical results on Windows (final wheel) and Ubuntu (final wheel).
- `examples/train_ppo_parallel.py --envs 4 --timesteps 40000 --max-steps 6000 --eval-workers 2` (Windows,
  final wheel): 40,960 timesteps, 7 natural training episodes across the 4 environments, unique episode
  seeds, model saved, reloaded with `SB3PolicyAgent` (prediction compared), evaluated: 4/4 matches complete
  (all truncated at 6,000 steps: the short-trained policy does not finish fights). A small infrastructure
  check, not a trained fighter.

### Compatibility (execution, final Windows wheel; inputs hashed before and after, unchanged)

- v2.2.0 example traces: 5 / 5 verify.
- Corrected v2.2.1 reference benchmark, **all 384 unique configurations** (`examples/benchmark_reference.toml`,
  8 workers): 384 / 384 found by gameplay id and identical (category, outcomes, method, round, simulated
  time, steps, statistics, returns) to the corrected rows derived from the v2.2.0 release asset.
- v2.2.0 PPO checkpoint: 6 / 6 evaluation matches identical in all those fields, returns included, when the
  evaluation uses the reward configuration recorded in the v2.2.0 manifest (a first attempt without it
  differed only in the returns, as expected).
- First match (`examples/first_match.py`) in the offline AlmaLinux container: side 1 KO after 2,512 steps,
  the same as v2.2.0 / v2.2.1; its trace verifies.

### Offline operation (execution)

- Windows, final wheel: `tools/offline_check.py --with-training` (Python audit hook in every process): all
  steps pass, zero refused attempts.
- Linux, OS level: the manylinux cp311 / cp312 / cp313 checks ran in a container started with
  `--network none` (only the loopback interface exists; connections to outside addresses failed with
  `ENETUNREACH` and name lookups failed). Installing from a local wheel directory, the first match, the
  offline workflow (live server and Python client with recording, parallel evaluation, registry,
  dashboard, export), `ufc-eval init / plan / run --workers 2` and the test suite all ran there. This
  covers every process, native code included, but only on Linux; no OS-level isolation was applied on
  Windows (that would need a firewall change, which was not made).

### Measurements

Repeated parallel throughput (5 runs per worker count on Windows and on WSL2) and the WSL2 analysis are in
[PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md#repeated-measurements-230-final-build).

### Not executed

- macOS builds and tests (no macOS machine at this point; see "v2.3.0 release checks" for the later
  GitHub Actions run, in which macOS failed). There is no macOS game package.
- Any CUDA run: no NVIDIA GPU. Only the "CUDA requested but unavailable" error path is tested.
- The GitHub Actions workflow (not run at this point; see "v2.3.0 release checks").
- OS-level network isolation on Windows.
- Human keyboard/gamepad playtesting (out of scope).

## v2.3.0 release candidate verification

Local release candidate, **not published**. Code commit `823b903` (later commits change only docs and one
test, see the end of this section). Everything below was executed on one laptop (Intel Core i5-1235U,
12 logical CPUs, 31.7 GB RAM): Windows 11 (build 26300) and Ubuntu 24.04 under WSL2 with WSLg. Counts
are separated by kind: *test cases* (pytest), *checks* (C++ `CHECK` assertions), *matches* (simulated
fights), *steps* (1/60 s control steps), *timesteps* (RL training).

### Builds

| Artifact | Built on | From | Toolchain |
|---|---|---|---|
| `ufc_env-2.3.0.tar.gz` (sdist) | Windows | `823b903` | scikit-build-core 1.1.2 via the in-tree backend |
| wheels cp311 / cp312 / cp313 `win_amd64` | Windows | the sdist | MSVC 19.50 (VS 2022), Python 3.11.6 / 3.12.16 (uv) / 3.13 |
| wheels cp311 / cp312 `linux_x86_64` | Ubuntu 24.04 | the sdist | GCC 13.3.0, glibc 2.39 (not manylinux) |
| game `UFC_Championship.exe`, `trace_verify.exe` | Windows | `823b903`, clean build directory | MSVC 19.44 (VS 2022 generator default toolset), static runtime |
| game from the Ubuntu package (`run.sh`) | Ubuntu 24.04 | fresh extract of the package | GCC 13.3.0 |

Not built: manylinux_2_28 wheels (no container runtime available on this machine; downloading a tool to
export the official image was not permitted here), macOS wheels (no macOS machine), Linux cp313.
These are configured in `pyproject.toml` / `.github/workflows/wheels.yml` (manual trigger only, never run).

### Automated tests (execution)

| Suite | Where | Result |
|---|---|---|
| C++ `logic_tests` (43 groups) | Windows MSVC, release build | 562,664 checks, 0 failures |
| C++ `logic_tests` | Ubuntu GCC 13.3 | 562,664 checks, 0 failures |
| pytest, release wheel in a fresh venv, tests copied outside the source tree, `-m "not train" -W error` | Windows py3.11 / 3.12 / 3.13 | 107 passed, 1 skipped (needs torch), 5 deselected (training) - each |
| same | Ubuntu py3.11 / 3.12 | 106 passed, 2 skipped (needs torch; needs `examples/`), 5 deselected - each |
| pytest full suite with SB3 | Windows py3.11, torch 2.15.0 CPU, SB3 2.9.2 (editable install of `823b903`) | 113 passed |
| pytest full suite with SB3 | Ubuntu py3.12, torch 2.15.0 CPU, SB3 2.9.2, release wheel | 113 passed |
| pytest full suite, **oldest allowed versions** (torch 2.0.1 CPU, SB3 2.4.0, gymnasium 1.0.0, pettingzoo 1.24.0, numpy 1.26.4) | Windows py3.11, release wheel | 113 passed (after the test fix noted below; before it: 112 passed, 1 failed - the test passed `num_cycles` to PettingZoo 1.24's `parallel_seed_test`, which does not accept it) |
| path-sensitive tests with pytest's temporary directory given as an 8.3 short path (`1C4992~1\...`) | Windows py3.11 | 17 passed |

What the new tests cover, by area (the C++ group `liveProtocol` and the Python files `test_live.py`,
`test_v222_stabilization.py`, `test_v230_features.py`):

- **Live protocol:** handshake, protocol mismatch, malformed JSON, non-object request, unknown op, oversized
  line (connection closed), invalid actions, `not_external`, stale / future / conflicting steps,
  duplicate submissions applied once, retry returning the cached transition, terminal sessions,
  pause / resume, ownership and tokens (wrong token, side in use, owner reattach without taking another
  client's side), rejected attach changing nothing, native-only sessions refused, disconnect without
  substitution, reattach, reattach timeout, action timeout (and none after the submitter disconnects),
  client timeout without advancing, server shutdown with the partial trace saved and verified,
  non-loopback bind refused, the `ufc-server` CLI.
- **Consistency of three interfaces** (same configuration and action sequence): direct C++ `FightEnv` +
  `NativeController` vs the protocol, step by step through a natural finish (C++ test); `MatchSession`
  vs the live client for seeds 0 and 42 (all per-step hashes, rewards, returns, statistics, category,
  result); two external models on two connections vs `MatchSession`; a live-recorded trace vs a
  `MatchSession`-recorded trace (identical command and hash lines) and direct C++ `trace_verify` on it.
  No difference was found, so no tolerance is used anywhere.
- **Parallel execution:** 1 vs 2 workers (identical rows apart from latency, identical summaries,
  traces verify), worker count bounds, a worker process killed by a plug-in (only its matches fail,
  all other rows present and in order), `KeyboardInterrupt` with 1 and 2 workers (status interrupted,
  the file is an exact prefix of the schedule, no remaining worker processes).
- **Vectorized environments:** Gymnasium `SyncVectorEnv` vs a single environment (episode returns equal,
  final observations equal, the reset step carries no reward, independent seed streams); episode return
  vs the reward formula on the final statistics; SB3 `DummyVecEnv` and `SubprocVecEnv` training.
- **PettingZoo seeding:** equal sequences, seed 0, reseeding, interleaved instances, entropy for an
  unseeded instance, `parallel_api_test`, `parallel_seed_test`, `MatchSession.reset(None)` unchanged.
- **Evaluation:** `plan` uses the run's schedule, gameplay selectors survive renumbering, legacy selectors
  and clear errors, `init` outside the repository, checkpoint identity by content, combat aggregates,
  `compute_summary` purity.
- **Export:** paths of every supported kind removed, source untouched, summaries reproduced from the copy,
  trace bodies byte-identical and verified, weights / binaries / unknown formats / symbolic links
  excluded, no mapping of original paths in the report.
- **Registry and dashboard:** register / update / validate (tampered checkpoint detected) / remove without
  deleting files, registry models in an evaluation, offline HTML (no scripts, no external URLs), loopback
  server.
- **Devices:** device string validation; `cuda` / `cuda:0` raise `DeviceUnavailable` on this machine (no
  CUDA). Stochastic inference uses a private RNG and leaves the global Torch RNG unchanged (CPU).
- **Trace floats:** ±0, subnormals, values near `FLT_MAX` round-trip bit-exactly; NaN/Inf/overflow/
  hexadecimal/garbled text rejected; the checked-in fixture written by MSVC is written byte-identically and
  read bit-exactly by GCC (both runs above).

### Real processes (execution, not mocked)

| Check | Windows 11 (release exe) | Ubuntu 24.04 WSLg (GCC build; package build) |
|---|---|---|
| replay exit codes with the game: verified 0, load failure 2, mismatch 3, window closed mid-replay 4 (normal close request: `WM_CLOSE` / `WM_DELETE_WINDOW`, never a kill), ordinary session closed 0 | all pass | all pass |
| the same through `ufc-watch --wait` (0, 2, 3, 4) | all pass | all pass |
| live viewer: Python agent vs server-side native Hard in the game window, full recorded match (4,431 steps) | identical to the headless server; trace verifies | identical; trace verifies |
| live viewer: a 1.5 s policy delay at step 600 | step 600 and fight clock 7.99996 s unchanged | same |
| live viewer: window closed mid-match | client sees the disconnect, game exits 0, partial trace (300 steps) verifies and matches the client's hashes | same |
| Windows-recorded live trace replayed by the GCC build (`trace_verify` and the game) | - | 4,431 / 4,431 verified, same final hash |
| Ubuntu package: fresh extract, `run.sh --build-only`, `--replay ... --replay-exit` | - | builds; replay verified, exit 0; live viewer check passes with the packaged binary |

`ufc-watch --wait` is also covered by mocked unit tests (`test_contracts.py`); the table above is the real
process.

### Compatibility (execution)

- v2.2.0 example traces: 5 / 5 verify with 2.3.0 (Windows).
- v2.2.0 PPO checkpoint: loads; reproduces 6 / 6 of its v2.2.0 evaluation matches (Windows).
- v2.2.1 corrected reference configuration, seed 20000 (128 matches), run with 2.3.0 and 4 workers:
  128 / 128 matches found by gameplay id and identical to the corrected v2.2.0 rows.
- First-match example from each fresh Windows wheel environment: side 1 KO after 2,512 steps, the same as
  v2.2.0 and v2.2.1; its trace verifies.
- Gymnasium automatic-reset sequence for seed 123: `[123, 12587170189557361101, 992822559630912803, ...]`,
  the same as recorded for v2.2.1.

### Installation paths (execution)

- sdist → wheel → fresh venv → tests from outside the source tree: Windows 3.11, 3.12, 3.13; Ubuntu 3.11,
  3.12 (tables above). From each fresh Windows environment also: `ufc-eval init`, `plan`, `run --workers 2`
  on the generated starter configuration (4 matches, complete).
- Editable install, Windows, Python 3.11.6, cp949, UTF-8 mode off, checkout path with Hangul and a space:
  install, import from another directory, first match, a new module and an edited module visible without
  reinstalling, uninstall (`.pth` and hook removed, interpreter still starts), reinstall, and a regular
  (non-editable) install of the same tree - all pass. Before the fix the interpreter of that environment
  failed to start (`UnicodeDecodeError: 'cp949' codec can't decode ...` in `site.addpackage`).

### Offline operation (execution)

`tools/offline_check.py --with-training` on Windows (Python 3.11): a Python audit hook in every process
(including the server and the evaluation workers) refuses non-loopback connections and name lookups.
The sanity probe (`example.org`) was refused; then local server + Python agent live match with recording,
parallel evaluation (2 workers), training (128 timesteps) and reloading a local SB3 policy on the CPU,
registry, dashboard (file and 127.0.0.1 server) and export all succeeded with **zero** refused attempts.

### Measurements (execution)

Parallel evaluation throughput, live protocol overhead and vectorized PPO timings are in
[PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md) and [LIVE_SIMULATION.md](LIVE_SIMULATION.md). In every
benchmark run all 128 matches completed with no failures or truncations and the rows equalled the
1-worker rows apart from timing fields.

### Not executed

- manylinux_2_28 build, `auditwheel` repair and an install on a glibc 2.28 system.
- macOS x86_64 and arm64 builds and tests (SDK; there is no macOS game package).
- Linux CPython 3.13.
- Any CUDA run: no NVIDIA GPU. Only the error path (CUDA requested, unavailable) was executed.
- The GitHub Actions workflow (written, never run).
- Human keyboard/gamepad playtesting (out of scope).

### Commits after `823b903`

Documentation, `tools/live_throughput.py`, and the PettingZoo-1.24-compatible call in
`test_pettingzoo_official_checks`. The released sdist/wheels are from `823b903`; the sdist therefore
contains the test file before that fix (the wheels contain no tests).

## v2.2.0 (historical)

The sections below, down to "Release verification (v2.2.0 artifacts)", are the v2.2.0 record and are
kept unchanged. Its reference-benchmark figures were corrected in 2.2.1 (see the next major section).

## Milestone status

| Milestone | Status | Principal files | Evidence |
| --- | --- | --- | --- |
| 1. Native layer | Done | include/Version.h, include/FightEnv.h, src/FightEnv.cpp, src/ReplayTrace.cpp, include/NativeController.h, src/NativeController.cpp, CMakeLists.txt, tests/logic_tests.cpp | MSVC Release; 40 groups, 562,504 checks, 0 failures; balance quick passed |
| 2. Python SDK | Done | pyproject.toml, python/src/bindings.cpp, python/ufc_env/{schema,actions,core,rewards,gym_env,pettingzoo_env}.py | Editable build, source archive, wheel from source archive, regular wheel installation; native/Python hash equality, Gym/PettingZoo checks |
| 3. Agents | Done | python/ufc_env/agents.py, python/tests/test_agents.py | Fixed/adaptive reset tests, loader and exception tests, 64-step PPO save/reload/frozen policy test |
| 4. Evaluation | Done | python/ufc_env/evaluation.py, examples/eval_scripted_vs_native.toml, python/tests/test_evaluation.py | Four natural example bouts, summary rebuild, verified replay, scheduling/failure/interruption tests |
| 5. Training | Done | examples/train_ppo.py, runs/ppo_easy_100k/{model.zip,model.manifest.json,training_report.json,evaluation/} | 100,000 actual timesteps, 218.796 s training, 13 completed natural training bouts plus one partial episode; reload checked; four held-out evaluation bouts |
| 6. Tests/docs | Done | python/tests/, docs/SDK.md, docs/RESEARCH.md, CHANGELOG.md, python/ufc_env/watch.py, examples/{first_match,custom_agent}.py | Installed-wheel pytest: 43 passed, 0 failed, 0 skipped in 18.50 s; optional-training exclusion: 41 passed, 2 deselected in 4.29 s; mocked launcher test; standalone custom-agent match |

The final native count includes exact command float round trips, native replay,
corruption index detection, non-ASCII paths, truncated parsing, isolated environments,
seed 0 mapping, native/adaptive resets and preservation of FightEnv move construction.
The original test suite remains included in that count. Earlier development failures
were corrected; the table records the final successful checks.

## Exact build and test commands

```powershell
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' -S . -B build-core -G 'Visual Studio 17 2022' -A x64 -DUFC_BUILD_GAME=OFF
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' --build build-core --config Release
build-core/Release/logic_tests.exe
build-core/Release/balance_sim.exe --quick
# Incremental native rerun after the final test/API changes:
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' --build build-core --config Release --target logic_tests
build-core/Release/logic_tests.exe

$env:CMAKE_GENERATOR='Visual Studio 17 2022'
$env:CMAKE_GENERATOR_PLATFORM='x64'
$env:PATH='C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin;' + $env:PATH
.venv-sdk/Scripts/python.exe -m pip install --no-build-isolation --no-deps -e .
.venv-sdk/Scripts/python.exe -m build --no-isolation
.venv-sdk/Scripts/python.exe -m build --no-isolation --wheel
.venv-sdk/Scripts/python.exe -m pip install --no-deps --force-reinstall dist/ufc_env-2.2.0-cp311-cp311-win_amd64.whl
.venv-sdk/Scripts/python.exe -m build --sdist --no-isolation
.venv-sdk/Scripts/python.exe -m pytest python/tests -q
.venv-sdk/Scripts/python.exe -m pytest python/tests -q -m 'not train'
git diff --check -- CMakeLists.txt README.md docs/RESEARCH.md include/FightEnv.h src/FightEnv.cpp tests/logic_tests.cpp
```

The editable build needed a local ASCII-escaped `.pth` path workaround for Python
3.11's CP949 decoder. The final regular-wheel installation does not need it. Tests
use `build-sdk/pytest-tmp` because the existing external pytest temp directory was
not writable in this sandbox. The source-wheel build emitted MSVC MSB8029 warnings
about incremental builds in a temporary directory; compilation and wheel creation
succeeded. No raylib, graphical or audio components were built.

The clean archive-to-wheel build was followed by an incremental wheel build to
preserve FightEnv's pre-existing move operations and expose copied trace snapshots.
Both final source and wheel artifacts include these changes. Source contents were
inspected for required fighter headers and absence of forbidden asset/build trees.
The native trace fixture is MSVC-specific evidence; on another compiler/platform,
regenerate it with the native logic tests before comparing cross-language hashes.

Artifact inspection found 89 source-archive files and 18 wheel members. The installed
package was confirmed to load from site-packages rather than the source checkout.
LICENSE and NOTICE are included in the wheel. No new source/doc/example file contains
Hangul characters; Unicode test paths use escapes.

SHA-256:

- `dist/ufc_env-2.2.0.tar.gz`: `bed60dedb47b472271e5a84552dacca5c66fcb62f25163981bb970ef40195c30`
- `dist/ufc_env-2.2.0-cp311-cp311-win_amd64.whl`: `4d104bb3fdae4ccfd3e380544147abac6fd7618eac900346cb650f5eee6df538`

## Executed evaluations, training and examples

```powershell
.venv-sdk/Scripts/ufc-eval.exe run examples/eval_scripted_vs_native.toml --out eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe summarize eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe replay eval_runs/scripted_vs_native/traces/m000000.ufctrace
.venv-sdk/Scripts/python.exe examples/train_ppo.py --timesteps 100000 --seed 0 --out runs/ppo_easy_100k
.venv-sdk/Scripts/ufc-eval.exe replay runs/ppo_easy_100k/evaluation/traces/m000000.ufctrace
.venv-sdk/Scripts/python.exe examples/first_match.py
.venv-sdk/Scripts/ufc-eval.exe replay runs/first_match.ufctrace
```

- `balance_sim --quick`: **2,176** bouts across its experiment loops, all uncapped.
  Breakdown: 224 equal-Hard roster, 256 difficulty mirrors, 64 corner mirrors,
  64 scripted-human, 256 equal-difficulty telemetry, 256 defensive-survivor,
  224 adaptive roster, 448 adaptive-vs-fixed, and 384 habit-probe bouts.
- Scripted-vs-Easy example: **4 natural bouts**, all KO, scripted W/D/L **4/0/0**,
  zero truncations/failures; Wilson win interval **[0.5101, 1.0000]**.
  Two complete side-swapped pairs; A-minus-B +1, bootstrap interval [+1,+1].
- Main PPO run: **100,000 timesteps**, **218.795997 seconds** of training,
  **13 completed natural training bouts**. Used episode seeds 0 through 13;
  the fourteenth episode was partial at the training budget boundary.
- Reloaded PPO evaluation: **4 natural bouts**, all KO, PPO W/D/L **0/0/4**,
  zero truncations/failures; Wilson win interval **[0.0000, 0.4899]**.
  Two complete pairs; A-minus-B -1, bootstrap interval [-1,-1]. Mean fight
  duration 103.3371 simulated seconds; terminal-only mean return -1.
- Standalone custom-agent example: **1 natural bout**, native side 1 won by KO
  in round 1, 39.86794 fighting seconds, 2,512 control steps.
- The full pytest suite's two optional training tests use **64 timesteps each**:
  **128 per full suite invocation**, separate from the main 100,000-timestep run.
  Repeated development test invocations are not combined into a training benchmark.
  Summary-statistics tests use explicitly synthetic result rows; these are not bouts.
- Replay checks apply already-recorded commands, not new independent match samples:
  native fixture **2,000** steps; scripted trace **830**; PPO evaluation trace
  **6,865**; first-match trace **2,512**. All checked hashes matched.

Runtime versions: Python 3.11.6; NumPy 2.4.6; Gymnasium 1.4.0; PettingZoo 1.28.0;
pytest 9.2.0; PyTorch 2.15.0+cpu; Stable-Baselines3 2.9.2; pybind11 3.1.0;
scikit-build-core 1.1.2. Build ID for the measured runs and final installed wheel:
`MSVC-1944/Windows/3934288-dirty`.

## Limits and viewer handoff

Ubuntu, GPU training, cross-platform bitwise replay, a second full optimization run,
and the actual graphical viewer were not tested. Ctrl+C handling was tested through
an injected KeyboardInterrupt, and the launcher was tested with a mocked subprocess.
The sample policy is weak; four held-out matches on one fighter pairing are not a
claim about general playing strength. The small bootstrap intervals can degenerate.

`include/ReplayTrace.h` is unchanged. Trace schema 1 uses ten header fields, two
8-field commands per step, a hexadecimal observation hash, and mandatory END/count.
C-locale floats have nine significant digits, UTF-8 paths are supported, and the
mismatch step is zero-based. Hashes include individual observation fields, no struct
padding. startRecording restarts from the current explicit nonzero seed; it is not
mid-fight capture. Variable recorded dt is rejected because the contract has one dt.

To produce a viewer-ready trace from Python, run `examples/first_match.py`, or call
`env.reset(native_seed_for(seed))`, `env.start_recording(...)`, synchronous step calls,
then `env.save_trace(path)`. Claude's viewer can use TracePlayer::stepOnce unchanged.
`ufc-watch TRACE --game PATH_TO_EXE` passes `--replay` and honors UFC_GAME. Front-end
files and the pre-existing build/ and build-linux/ directories were not edited here.

## Release verification (v2.2.0 artifacts)

Performed after the SDK milestones above, on the release commit `a601baf` (the wheels report
`build_id` `.../v2.2.0-a601baf`; later commits only changed documentation).

| Step | Environment | Result |
| --- | --- | --- |
| sdist build (`python -m build --sdist`), 90 files, no assets/PDF/non-English names | Windows, Python 3.11 | ok |
| Wheels built from that sdist (`pip wheel --no-deps sdist`) | Windows py3.11, py3.13; Ubuntu 24.04 py3.11, py3.12 (GCC 13.3) | 4 wheels |
| Fresh venv + `pip install <wheel> pytest`, tests copied outside the checkout, `pytest -m "not train" -W error` | each of the 4 | 42 passed, 2 deselected |
| Full suite incl. SB3 training integration | Windows py3.11, Ubuntu py3.12 | 44 passed |
| `ufc-eval replay` of a Windows-recorded trace | Ubuntu py3.11, py3.12 | 2,512/2,512 hashes verified |
| `ufc-eval replay` + game viewer (`ufc-watch --wait`) of a Linux-recorded trace | Windows py3.13 + game | 2,031/2,031 verified, exit code 0 |
| Game viewer `--replay --replay-exit` | Windows | 2,512/2,512 steps verified, exit code 0 |
| C++ `logic_tests` | Windows MSVC (game build) | 40 groups, 562,504 checks, 0 failures |
| Reference benchmark `examples/benchmark_reference.toml` | Windows py3.11 | 672 matches, all natural |
| PPO 1,000,000 timesteps + held-out evaluation, generalization config | Windows py3.11, CPU | see docs/SDK.md (40/40 vs Easy in the training pairing; 0/10 vs Hard and vs the scripted agent) |

Fixed during release verification: Windows `os.replace` PermissionError on result files (retry),
viewer start-up while the menu fade was running, a C++ test writing a fixture into the working
directory, and the pytest suite now registers its marker in `conftest.py` so it runs outside the
repository. `ufc-watch` gained `--speed`, `--exit-when-done` and `--wait`.


## v2.2.1 release verification

Release commit `e72d26c`; every SDK wheel reports `build_id` `.../v2.2.1-e72d26c`. Kinds of checks are
labelled: **unit** (pytest / C++ test functions), **mocked** (subprocess replaced), **execution**
(real simulation or real game process).

### Fixes and their checks

| Fix | Check | Kind | Result |
| --- | --- | --- | --- |
| 1 Duplicate gameplay | `test_v221_fixes.py`: overlapping lists + fighter_swap, identical-fighter matchups, non-overlapping lists, policy-seed identity across sides, pair grouping, different opponents not merged, `duplicates` = error / keep_for_timing, reference schedule = 384 unique (v2.2.0 setting = 672 with 288 repeats), `deduplicate_results` | unit | passed |
| 1 | Independent re-analysis of the published v2.2.0 artifact (SHA-256 `c3ecb0c6...a8cb` verified): 672 rows, 384 unique, 96 x1 and 288 x2, 0 duplicate groups with differing gameplay | execution (data) | confirmed |
| 1 | `ufc-eval dedupe` on that artifact: Easy 86/96, Normal 20/96, Hard 0/96, Hard adaptive 0/96 | execution (data) | matches the expected corrected counts |
| 1 | Corrected configuration, seed 20000 only, run with the release wheel: 128 matches scheduled, 0 duplicates, 128/128 identical to the corrected v2.2.0 rows | execution | passed |
| 1 | PPO evaluations in the v2.2.0 artifact checked for duplicates: 140/140 and 40/40 unique | execution (data) | unaffected |
| 2 Gym automatic reset | `test_v221_fixes.py`: equal seeds -> equal multi-episode sequences, different seeds differ, explicit reseed reproduces, seed 0, automatic resets advance, explicit seeds unchanged, unseeded start uses entropy | unit | passed |
| 2 | Release-check script in every fresh environment: sequence for seed 123 identical on Windows and Ubuntu (`123, 12587170189557361101, 992822559630912803, ...`) | execution | passed |
| 3 Replay exit status | `logic_tests` group "replay exit status": verified, mismatch, load failure, interrupted (incl. restart), ordinary pass-through, real TracePlayer runs | unit (C++) | passed |
| 3 | Game process (`UFC_Championship.exe` from the v2.2.1 Windows zip, fresh extraction): full replay `--replay-exit` -> 0; corrupted hash -> 3; garbage file -> 2; window closed with a normal close request (`CloseMainWindow`, not a kill) 6 s into a replay -> 4; ordinary game closed -> 0 | execution (graphical, Windows) | passed |
| 3 | `ufc-watch --wait` returns the game's code (help text documents 0/2/3/4) | mocked | passed |

### Test counts (actual)

| Suite | Environment | Result |
| --- | --- | --- |
| C++ `logic_tests` | Windows MSVC (game build) | 41 groups, 562,520 assertions, 0 failures |
| `balance_sim --quick` | Windows | completed, no capped bouts |
| SDK pytest `-m "not train" -W error`, release wheel in a fresh venv, tests copied outside the checkout | Windows py3.11, py3.13; Ubuntu 24.04 py3.11, py3.12 | 57 passed, 2 deselected, on each |
| SDK pytest full suite incl. SB3 | Windows py3.11, Ubuntu py3.12 | 59 passed on each |

### Compatibility checks (execution, every fresh environment)

- `examples/first_match.py`: same result as v2.2.0 (natural, side 1 KO, 2,512 steps).
- All 5 traces in the v2.2.0 example-results artifact replay with 2.2.1 and verify.
- Explicit seed 0: two runs identical.
- v2.2.0 PPO checkpoint (`runs/ppo_shaped_1m/model.zip`) loads with 2.2.1 and reproduces 6/6 of its
  v2.2.0 evaluation matches exactly (Windows py3.11 and Ubuntu py3.12 with SB3).

### Game packages (execution)

- Windows zip (fresh extraction): replay exit codes as listed above.
- Ubuntu tar.gz (fresh extraction, WSLg on Ubuntu 24.04): `./run.sh --build-only` built the game;
  `./run.sh --replay <Windows-recorded trace> --replay-exit` started without rebuilding and finished
  2,512/2,512 steps verified, exit code 0. Window-close interruption was exercised on Windows only.
