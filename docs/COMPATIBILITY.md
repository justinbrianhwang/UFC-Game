# Compatibility (2.4.0)

| Contract | Legacy (default) | Advanced (opt-in) |
|---|---|---|
| Combat rules | v2.3.0 rules, unchanged | `advanced-1` ([ADVANCED_COMBAT.md](ADVANCED_COMBAT.md)) |
| Observation | schema 1, 109 values | schema 2, 164 values (schema 1 + advanced block) |
| Action | schema 1, `MultiDiscrete([3,2,2,12,3])` | schema 2, `MultiDiscrete([3,2,2,12,3,13,2,2])` |
| Reward | `reward_v1` | `reward_v2` (default) or `reward_v1` |
| Trace file | `UFCTRACE 1`, v1 state hash | `UFCTRACE 2` with `ruleset=advanced`, three extra command fields per side, v2 state hash |
| Live protocol | 1 or 2 | 2 |
| Evaluation | configurations without `ruleset` (or `"legacy"`) | `ruleset = "advanced"` |

## What stays exactly the same under the Legacy ruleset

Fighter statistics and roster, seed mapping (`native_seed_for`), input buffering, simultaneous
actions, the random stream, every state hash, trace files, checkpoint manifests and loading, evaluation
configurations, gameplay identities, row fields, save files and profiles, the Gymnasium and PettingZoo
interfaces and their seeding, and every protocol-1 message.

Evidence (2.4.0 release-candidate verification, Windows 11, MSVC; details in
[SDK_VERIFICATION.md](SDK_VERIFICATION.md#v240-release-candidate-verification)):

- C++ Legacy suite `logic_tests`: 562,665 checks / 0 failures (the one check added since 2.3.0 replaced
  "protocol 2 is refused" with "protocols 0 and 3 are refused").
- `tools/legacy_regression.py --checkpoint`: the five v2.2.0 example traces verify; all **384** unique
  configurations of the corrected v2.2.1 reference benchmark are identical (category, outcomes, method,
  round, simulated time, steps, statistics, returns) to the corrected rows; the v2.2.0 PPO checkpoint
  reproduces 6 / 6 of its evaluation matches with the reward configuration recorded in its manifest. The
  baseline files were hashed before and after (unchanged).
- Player profiles: a profile written by the v2.3.0 code (built from the v2.3.0 tag) loads in 2.4.0 and is
  written back byte for byte; the 2.4.0 code writes the same bytes for the same content; v2.3.0 reads a
  2.4.0 profile (it ignores the three new settings `ruleset=`, `commentary=`, `highlight=`).
- Live protocol 1 clients, Legacy sessions, parallel evaluation and the v2.3.0 server hardening tests are
  part of the Python suite (all passed).

## Deliberate changes visible to existing users

- `SimulationClient` now says protocol 2 in `hello`. A 2.4.0 server accepts it; to talk to a 2.3.x
  server use `SimulationClient(..., protocol=1)`.
- Engine version 2.4.0, native API version 2 (`FightEnv(..., ruleset=...)`, `legal_grapple_mask`,
  `grappling`, `advanced_hash`, `hash_observation_v2`).
- Trace float parsing no longer depends on the C++ library's `operator>>(float&)` (values are read as
  double and rounded once); every 2.3.0 trace reads to the same bits (the cross-library float fixture
  passes unchanged).
- GCC and Clang builds use `-ffp-contract=off`: results no longer depend on whether the compiler fuses
  multiply-adds. On x86-64 this changes no generated arithmetic (no FMA without `-mfma`); it is meant to
  fix the Apple Silicon differences seen in 2.3.0. **Not verified on macOS** (no macOS machine; remote
  runners were not used for this release candidate).

## Checkpoints

A manifest without a `ruleset` key (all 2.2.x / 2.3.0 checkpoints) is a Legacy, schema-1 policy.
`SB3PolicyAgent` checks the manifest's ruleset and schemas against the checkpoint's spaces when loading,
and against the match in `reset()` - before the first action. A Legacy policy in an advanced match (or
the reverse) raises `ValueError` instead of running on an incompatible observation. There is no automatic
conversion: a policy for the advanced ruleset has to be trained on schema 2.

## Comparing results across rulesets

Legacy and advanced results are separate experimental tracks: win rates, finish methods and durations
are not directly comparable (the rules differ). Evaluation manifests, rows (`ruleset` key) and gameplay
identities keep them apart; an advanced configuration never shares a gameplay identity with a Legacy
one.
