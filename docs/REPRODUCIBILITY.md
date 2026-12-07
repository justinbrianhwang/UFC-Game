# Reproducibility

This page describes what UFC-Game v2.4.0 reproduces exactly, what it reproduces only statistically, how
results are identified, and how to check a result on your own machine. Nothing here needs a paid service:
every check runs locally on a CPU.

## What is exact and what is not

| Item | Guarantee | How it is checked |
|---|---|---|
| A match (Legacy or Advanced) from a seed and a command stream | Bit-identical on the same build and platform | `trace_verify`, the replay hash in every trace |
| Legacy ruleset vs v2.2.0/v2.3.0 | Identical state hashes for the same seeds and commands | `tools/legacy_regression.py` (stored traces, a reference table and a v2.2.0 checkpoint) |
| Built-in AI (native agents) | Deterministic from the match seed | part of the trace hash |
| Observation perturbations (`perturb_v1`) | Deterministic from the episode root seed and side | `python/tests` (perturbation reproducibility) |
| RGB frames from the CPU rasterizer | Deterministic for the same build, preset and state | `python/tests` (rendering on/off gives the same trajectory) |
| Game presentation (commentary text, finishing replay, analysis) | Never changes the simulation; commentary uses its own stream | `advanced_tests` (neutrality checks) |
| Neural-network training (PyTorch, SB3) | Seeded, but **not** bit-identical across machines, thread counts or library versions | compare with confidence intervals, not single numbers |
| Cross-platform equality (Windows vs Linux vs macOS) | Expected for the integer/float paths that are compiled without FMA contraction (`-ffp-contract=off` on GCC/Clang); verified only where stated in the release's verification report | `trace_verify` on each platform |

"Deterministic" here always means: same build, same inputs, same seeds. It is not a claim of universal
reproducibility across every compiler, CPU or library version.

## Seeds and random streams

Every source of randomness has its own stream, so adding a feature does not shift the numbers another
feature sees.

* **Match.** `MatchConfig.seed` seeds the Legacy stream. The advanced rules use a second stream derived from
  the same seed (`seed * 2654435761 + 0x9e3779b9`), so Legacy matches consume exactly the numbers they did
  before v2.4.0. A seed of 0 means "random" in the C++ API; the Python `MatchSession` maps every explicit seed
  (including 0) to a nonzero native seed with `native_seed_for` and records it.
* **Built-in AI.** Seeded from the match streams (Legacy AI from the Legacy stream, advanced decisions from
  the advanced stream).
* **Python agents.** Each side's policy seed is derived from the episode root seed and recorded; agents must
  use a private generator (`numpy.random.default_rng(seed)`), never the global one.
* **Perturbations.** `perturb_v1` draws from `SeedSequence(root, side)`, independent of policy streams.
* **Gymnasium automatic resets.** `reset()` without a seed draws the next episode seed from the wrapper RNG
  (`env.np_random`), and `info["seeds"]` says where the seed came from.
* **Game only.** The graphical game picks a random nonzero match seed per fight (play stays as varied as
  before). Commentary templates use a stream derived from that seed; they never touch the match.

## Traces

A trace (`UFCTRACE 1` for Legacy, `UFCTRACE 2` for Advanced) stores the engine version, fighters, seed,
control step, every command of both sides and the final state hash. Schema 2 adds the advanced command fields
and hashes the advanced state (`hashObservationV2`, which includes hidden grappling state). Traces with
custom fighters embed their canonical definitions (`fighter_defs`), so a trace is self-contained.

```bash
trace_verify path/to/match.ufctrace          # exit code 0: the re-simulation reproduces the recorded hash
ufc-eval replay path/to/match.ufctrace             # the same check from Python (prints the verification result)
UFC_Championship --replay path/to/match.ufctrace
```

The finishing replay in the game is a cinematic feature, not a verification tool: it re-simulates the
recorded update stream of the fight in a separate match and is shown only if the re-simulated final state
hash equals the real one. Scientific checks use `trace_verify`.

## Identity of results

* **Configurations.** `ufc-eval`, `ufc-bench` and `ufc-league` compute a configuration identity (SHA-256 of a
  canonical JSON) from everything that affects the outcome: ruleset, fighters, rounds, seeds, observation and
  perturbation settings, policy specifications and custom-fighter definitions. A checkpoint enters the
  identity by its SHA-256, never by its path.
* **Models.** The model registry stores a content id (SHA-256 of the checkpoint) and a manifest with the
  training command, seeds, library versions, device, budget and evaluation evidence. Loading checks the
  manifest hash and refuses incompatible rulesets or schemas.
* **Custom fighters.** Canonical definition plus fingerprints (FNV-1a 64 in C++, SHA-256 in Python).
* **Runs.** Every run directory has a `manifest.json` (engine version, native API version, control step,
  observation manifest, Python and library versions, torch runtime, platform) and refuses to overwrite an
  existing run.

## Re-running the checks

The commands below are the ones used for the v2.4.0 verification (paths relative to the repository; build
directories are examples).

```bash
# C++ suites (Legacy and Advanced)
cmake -S . -B build -DUFC_BUILD_GAME=OFF && cmake --build build --config Release
build/Release/logic_tests            # or build/logic_tests on Linux
build/Release/advanced_tests

# Python SDK
pip install .
python -m pytest -m "not train" python/tests       # fast suite
python -m pytest -m train python/tests             # short real training runs (CPU)

# Legacy regression against the v2.2.0 reference (traces, state table and checkpoint)
python tools/legacy_regression.py --baseline <dir with v2.2.0 traces/reference/checkpoint> --out results/legacy_regression

# Offline check: everything above runs with networking disabled
python tools/offline_check.py --work results/offline_check
```

Results that depend on training (model zoo, self-play, league, benchmark tables) are reported with their
budget, seeds, device and confidence intervals. Re-running them gives statistically comparable, not
identical, numbers.

## Known limits

* Floating-point results can differ between compilers or CPU instruction sets; cross-platform equality is
  claimed only for the platforms listed as verified in the release's verification report.
* PyTorch on CPU uses multiple threads by default; set `torch.set_num_threads(1)` and fixed library
  versions if you need closer repeatability of training runs.
* GPU (CUDA) execution is optional and was not part of the verified configuration unless the release's
  verification report says otherwise.
