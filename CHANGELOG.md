# Changelog

## 2.4.0 - Advanced Combat & AI Research Platform (local release candidate, not published)

Everything runs locally on the user's computer; no hosted service, account, API key or paid resource is
used or required. The default ruleset is still Legacy: existing traces, checkpoints, configurations,
profiles and protocol-1 clients behave exactly as in 2.3.0.

### Added
- **Advanced combat engine** (ruleset `advanced-1`, opt-in; docs/ADVANCED_COMBAT.md,
  docs/COMBAT_STATE_MACHINE.md): orthodox/southpaw stance and stance switching, feints, clinch with
  control, takedowns and takedown defense (sprawl), five shared ground positions (full guard, half guard,
  side control, mount, back control) with top/bottom roles, advances, sweeps/reversals, escapes and
  stand-ups, ground strikes, choke and armbar submissions with escape, cage interaction, referee
  stand-ups, grappling statistics and grappling-aware judging. A separate random stream keeps the Legacy
  stream untouched. Native advanced AI layer; context-sensitive SIMPLE and PRO controls.
- **Research SDK v2**: ruleset selection in `FightEnv`, `MatchSession`, Gymnasium, PettingZoo, the live
  client and evaluation; observation schema 2 (164 values), action schema 2
  (`MultiDiscrete([3,2,2,12,3,13,2,2])`) with an advisory public action mask, `reward_v2`
  (terminal + potential-based shaping that cannot be farmed by cycling positions), trace schema 2
  (`UFCTRACE 2`, hash includes hidden grappling state), live protocol 2 (negotiated; protocol-1 clients
  keep working on Legacy sessions), machine-readable specs in `docs/spec/`.
- **Visual and multimodal observations** (docs/VISUAL_OBSERVATIONS.md, docs/MULTIMODAL_AGENTS.md): the
  game's scene and figure art behind a `Canvas` interface, rendered by raylib in the game and by a CPU
  rasterizer in the SDK; `observation_mode` `state` / `rgb` / `multimodal` / `semantic`, presets,
  grayscale, frame stacks, sampling frequency, arena/broadcast cameras, ego view; versioned
  observation-layer perturbations (`perturb_v1`); bounded live frame transport; a strict local LLM/VLM
  adapter interface (no model is downloaded or bundled).
- **Model zoo** (`ufc-zoo`, docs/MODEL_ZOO.md): public baselines (no-op, random with optional mask,
  rule-based, public adaptive), native fixed/adaptive references, DQN on a published discrete catalogue,
  PPO with MLP, LSTM (sb3-contrib) and causal history Transformer, behaviour cloning with trajectory-level
  splits, CNN, ViT and multimodal PPO; manifests with parameter-update, loss, reload and evaluation
  evidence; `ZooPolicyAgent` with compatibility refusal and per-episode state reset.
- **Self-play and AI league** (`ufc-selfplay`, `ufc-league`, docs/SELF_PLAY.md, docs/AI_LEAGUE.md):
  bounded snapshot population (uniform / recent / PFSP sampling), per-episode frozen opponents with
  immutability checks; round robin and knockout on the canonical evaluator, schedule-order Elo,
  standings, head-to-head matrix with Wilson intervals.
- **Benchmark suite** (`ufc-bench`, docs/BENCHMARK_PROTOCOL.md, docs/METRICS.md, docs/GENERALIZATION.md,
  docs/ROBUSTNESS.md): shared `metrics_v2` with explicit denominators, bootstrap and paired statistics,
  clean / robustness / generalization / adaptation conditions; dashboard sections for grappling, league
  and benchmark results.
- **Game**: advanced presentation (clinch, shots, sprawl, ground positions, ground strikes, submissions,
  stance switch), advanced HUD with position, stances, effort and submission bars and context controls,
  RULES setting (classic / advanced), custom fictional fighters from validated JSON
  (docs/CUSTOM_FIGHTERS.md, `examples/fighters/`), event-driven commentary (off / normal / frequent),
  finishing replay shown only after a verified re-simulation (never changes the result or records),
  tactical analysis on the result screen (TAB).
- Tools: `tools/cross_interface_check.py` (one seeded action sequence through MatchSession with state /
  RGB / multimodal observations, PettingZoo, the TCP server with and without an attached viewer, the C++
  `trace_verify` and the game's live mode), `tools/env_checkers.py` (official Gymnasium / PettingZoo checkers
  for every ruleset and observation mode), `tools/research_validation.py` (independent recomputation of
  summaries, league standings and Elo, trace re-simulation against rows, dashboard values),
  `tools/zoo_latency.py`, `tools/soak_check.py`, `tools/live_stress.py --ruleset advanced`,
  `tools/legacy_regression.py`, `tools/advanced_balance.cpp`, `tools/export_specs.py`. Docs: COMPATIBILITY, REPRODUCIBILITY, OBSERVATION_SCHEMA_V2,
  ACTION_SCHEMA_V2, REWARD_DESIGN.

### Changed
- Engine version 2.4.0, native API version 2. `SimulationClient` says protocol 2 in `hello`; use
  `protocol=1` for a 2.3.x server.
- Trace float parsing reads values as double and rounds once (independent of the C++ library's
  `operator>>(float&)`); GCC/Clang builds use `-ffp-contract=off`. Both target the macOS differences
  seen in 2.3.0 and are **not verified on macOS**.
- Submissions have a start cost and a short retry lockout (removes an attempt loop found in balance runs).
- Player profile: new keys `ruleset=`, `commentary=`, `highlight=` written only when not default, so a
  2.3.0 profile reads and writes back unchanged.

### Not included / not verified
- macOS wheels and any macOS run; CUDA execution (no NVIDIA GPU); human keyboard/gamepad playtesting.
- Checkpoints in the release are small smoke examples, not competitive fighters.

## 2.3.0 - Live Agent Control & Parallel Simulation

Everything runs locally on the user's computer; no hosted service, account, API key or paid resource
is used or required.

### Added
- **Local simulation server and live protocol 1** (`ufc-server`, docs/PROTOCOL.md): loopback-only TCP,
  newline-delimited JSON with bounded message size and strict validation, session ownership tokens,
  monotonic step ids, duplicate/stale/future/conflicting step handling (a retry never applies a step
  twice), pause / resume / reset / close, server-side native AI opponents, recording into a trace
  directory, reattach and action timeouts. One authoritative C++ `FightEnv` per session; both sides'
  commands are validated and applied in a single 1/60 s step; waiting never advances simulated time.
- **Python live client** (`ufc_env.client`): `SimulationClient`, `LiveMatch.reset/step/observe/
  pause/resume/save_trace/close/retry_last`, `play_live_match`; schema-1 observations and actions,
  rewards with `RewardConfig`. A live match equals the `MatchSession` match with the same seeds and
  actions (observations, rewards, statistics, state hashes, trace body).
- **Live graphical mode** (`UFC_Championship --live`): the game hosts the server and draws the active
  session's authoritative state with policy names, controller types, connection state, step,
  steps/s, policy wait time and a "waiting for policy" indicator; recording and `--live-exit`.
- **Parallel evaluation** (`ufc-eval run --workers N`): spawn-based worker processes, bounded in-flight
  window, a single writer in schedule order, identical results for every worker count, worker-crash
  isolation (only the crashing match fails), clean interruption. `tools/bench_parallel.py` measures it.
- **Vectorized PPO example** (`examples/train_ppo_parallel.py`): SB3 `SubprocVecEnv`/`DummyVecEnv`,
  independent per-environment episode seed streams, explicit device, save / reload / evaluate.
- **Local model registry** (`ufc-models`, docs/MODEL_REGISTRY.md) and `model = "name"` in evaluation
  configurations; built-in entries for the scripted agent and all native AI levels.
- **Experiment dashboard** (`ufc-dashboard`, docs/EXPERIMENT_DASHBOARD.md): self-contained offline HTML
  or a 127.0.0.1 server, built on the same summary function as `summary.json`.
- Examples: `live_agent.py`, `live_two_models.py`, `numpy_policy_agent.py` (non-PyTorch adapter),
  `parallel_benchmark.toml`. Tools: `trace_verify` (direct C++ replay), `replay_exit_check.py`,
  `live_viewer_check.py`, `offline_check.py`, `window_close.py`, `live_throughput.py`, `live_stress.py`
  (16 recorded sessions with a malformed-request and a connection flood), `vec_autoreset_check.py`
  (SB3 vectorized automatic resets against single-environment replays); `bench_parallel.py --repeat N`.
- Wheels: manylinux_2_28 x86_64 wheels built with cibuildwheel in the official manylinux image and repaired
  with auditwheel; the manual workflow now uses the current free runners (`macos-15-intel`, `macos-15`,
  `windows-2025`, `ubuntu-24.04`) and current action versions.
- Summaries: per-agent combat means (damage, strikes, accuracy, knockdowns, final stamina); rows record
  final health and stamina. `compute_summary` is a pure function.

### Fixed
- Gymnasium vector environments overflowed on uint64 seeds >= 2**63 in `info["seeds"]` (int64 info
  arrays); seeds are now an `int` subclass that Gymnasium stores in object arrays.
- The client closes its socket when the server drops the connection.
- Live recording never replaces an existing trace file: session ids restart at `s1` for every server, so a
  second server run with the same trace directory used to overwrite the first run's `s1-e1.ufctrace`; a
  suffix is now added. `close` and server shutdown also re-save an episode that was saved earlier with
  `save_trace`, so steps after that save are kept.
- Live server resource bounds: `max_connections` (1-32) and `max_sessions` (1-64) are validated; during a
  connection flood at most 16 refused connections wait for their error message; on POSIX a descriptor
  that `select()` cannot watch is closed.
- `ufc-eval export` treated the end of a build id such as `GCC-14.2.1 20250110 (Red Hat 14.2.1-11)/Linux/<commit>`
  (manylinux toolchain; Apple clang has the same shape) as a local path and replaced it in the shared copy;
  a path is no longer recognised directly after a closing bracket. Found by the manylinux wheel tests.
- Release packaging: the ID3 artist tag of the three music files contained the author's personal account
  name, and the song-page links pointed to that account; both were removed together with Suno's
  now-invalid C2PA signature block (it signs every byte of the file). The audio frames are byte-identical
  and the "made with suno" comments remain.

### Unchanged
- Combat rules, fighter statistics, input buffering, simultaneous action semantics, career/profile
  data, observation schema 1, action schema 1, `reward_v1`, trace schema 1, Gymnasium and PettingZoo
  interfaces. v2.2.x checkpoints and traces load and replay.

### Known limitations
- **macOS is not supported in 2.3.0.** On GitHub's free macOS runners the cp311 wheels build, but tests
  fail: trace float parsing with the macOS C++ standard library (`Invalid numeric field`, Intel and Apple
  Silicon), and on Apple Silicon a terminal reward of 0.9999999999999999 instead of 1.0 and a failed
  replay of the native trace fixture (results differ from x86-64 in the last bits). No macOS wheel is
  released; fixing this is follow-up work. There is no macOS game package.
- **CUDA** is selectable (`cuda`, `cuda:N`) but no GPU run was executed (no NVIDIA GPU was available).

## 2.2.2 - SDK stabilization (local, not released separately; included in 2.3.0)

### Fixed
- **PettingZoo seeded resets.** `UFCParallelEnv.reset()` without a seed now draws the next episode seed
  from the environment's own generator (seeded by the last explicit seed), as `UFCGymEnv` does since
  2.2.1. `infos[agent]["seeds"]` reports the episode seed and its source. Explicit seeds are unchanged.
- **Editable installs from non-ASCII paths.** Python before 3.13 reads `.pth` files in the locale
  encoding; the editable `.pth` written by scikit-build-core contained the raw UTF-8 checkout path, so
  on, for example, Korean Windows (cp949, UTF-8 mode off) the environment's interpreter could not start.
  An in-tree build backend (`python/build_backend`) now writes that line as ASCII-escaped Python.
- **Trace float parsing is library-independent.** MSVC accepted hexadecimal floats such as `0x1p-3` in
  trace command fields while libstdc++ rejected them; only decimal text is accepted now. A checked-in
  fixture with signed zeros, subnormals and values near `FLT_MAX` must be written byte-identically and read
  bit-exactly by every C++ standard library.

### Added
- `ufc-eval plan CONFIG` (the exact schedule `run` executes, with pair ids and stable gameplay ids),
  `ufc-eval init --out FILE` (a valid starter configuration from the installed package) and
  `record_traces` selectors `gameplay:<id prefix>` that do not change when matches are renumbered.
- `ufc-eval export RUN --out SHARE`: a sharing copy with local paths replaced by placeholders, model
  weights, symbolic links and unknown formats excluded, trace bodies byte-identical and replay-verified,
  and an `export_report.json` with file hashes and replacement counts.
- Explicit compute devices for SB3 policies and the PPO example (`cpu`, `cuda`, `cuda:N`; requesting an
  unavailable CUDA device is an error, never a silent CPU fallback) and runtime/version records.
- Gameplay identities identify checkpoint files by SHA-256 instead of by path.

## 2.2.1 - Evaluation & Reproducibility Fixes

### Fixed
- **Duplicate gameplay in evaluation schedules.** Overlapping fighter lists combined with
  `fighter_swap = true` scheduled identical gameplay twice. The v2.2.0 reference benchmark ran 672
  executions of only 384 unique configurations (288 repeats with identical results) and reported the
  repeats as additional matches. The scheduler now identifies each job by a canonical `gameplay_id`
  and drops repeats by default (`duplicates = "drop" | "error" | "keep_for_timing"`); pair ids name the
  assignment actually played. `examples/benchmark_reference.toml` now uses `fighter_swap = false`
  (384 unique matches).
- **Corrected reference results** (derived from the original v2.2.0 rows, not re-simulated): scripted
  agent vs native AI Easy 86/96 (89.58 %), Normal 20/96 (20.83 %), Hard 0/96, Hard adaptive 0/96
  (v2.2.0 report: 148/168, 32/168, 0/168, 0/168). New `ufc-eval dedupe` derives such corrected
  datasets with full provenance. The PPO evaluations had no duplicates and are unchanged.
- **Gymnasium automatic resets.** `UFCGymEnv.reset()` without a seed drew OS entropy instead of using
  the environment's seeded `np_random`; it now derives the next episode seed from that RNG, so seeded
  multi-episode runs are reproducible. Explicit-seed resets (including `examples/train_ppo.py` and all
  `ufc-eval` matches) behave exactly as before.
- **Replay exit status.** Closing the game before a `--replay` finished returned 0, the "verified"
  code. Replay completion is now tracked explicitly: 0 verified, 2 load failure, 3 mismatch,
  4 interrupted. Games started without `--replay` keep exit code 0.

### Compatibility
- Observation schema 1, action schema 1, `reward_v1` and trace schema 1 are unchanged; v2.2.0
  checkpoints and traces load and replay with 2.2.1. Combat, fighter stats, damage, input buffering
  and save files are unchanged.

## 2.2.0 - Python Agent SDK and Automated Evaluation

### Added
- **`ufc_env` Python package** (pybind11 bindings of the C++ core, built with scikit-build-core):
  a faithful low-level `FightEnv` binding, synchronous two-agent `MatchSession`, a Gymnasium
  environment (one learner vs a configured opponent) and a PettingZoo parallel environment.
- Versioned contracts: SDK 2.2.0, observation schema 1 (109 ego-centric float32 fields), action
  schema 1 (MultiDiscrete + validated low-level commands), reward config `reward_v1`.
- Agent plug-in interface (`reset` / `act` / `close`, `module:Class` loader) with scripted, native AI
  (fixed or adaptive, labelled privileged) and Stable-Baselines3 policy agents; checkpoints carry a
  manifest that is checked against the schemas.
- `ufc-eval`: config-driven batch evaluation with side and fighter swaps, durable CSV/JSONL rows,
  manifests (engine/build/schema versions, seeds, policy and checkpoint hashes), Wilson intervals,
  paired side-swap bootstrap, separate truncation and failure counts.
- `examples/train_ppo.py`: PPO + MLP training, save, reload and evaluation through the standard runner;
  evaluation configs for a reference benchmark and a generalization check.
- Fight recording (`.ufctrace`, schema 1) with per-step observation hashes; headless verification
  (`ufc-eval replay`) and **game replay viewer** (`UFC_Championship --replay`, `ufc-watch`) that
  re-simulates the recorded commands through the same `FightEnv` and verifies every step.
- Explicit seed mapping for Python (`seed=0` is deterministic), engine version and build id metadata.

### Changed
- The game reads its command line as UTF-8 on Windows (non-ASCII paths work for `--replay`).
- Legacy C++ behaviour is unchanged: combat rules, fighter stats, damage, input buffering, save files
  and `seed 0 = random` for `Match` / `FightEnv` used directly from C++.

### Verified
- C++ tests (MSVC and GCC), SDK tests from installed wheels in fresh environments on Windows
  (Python 3.11, 3.13) and Ubuntu 24.04 (Python 3.11, 3.12), Windows-recorded traces replayed on
  Linux with matching hashes, game viewer replay verified. Details in `docs/SDK.md`.

## 2.1.0 - Adaptive AI, tournament, exhibition, research API
- Adaptive AI with HUD reads, 8-man tournament, AI-vs-AI exhibition, corner advice, achievements,
  key bindings, headless `FightEnv` / `simulateBout`, non-commercial research disclosures.

## 2.0.2 - Verification pass and playtest build
## 2.0.1 - Stabilization and balance
## 2.0.0 - Championship, versus, simple controls, records
## 1.1.0 - Windows and Ubuntu packages
## 1.0.0 - First release
