# Changelog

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
