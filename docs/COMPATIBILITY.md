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

Evidence on the 2.4.0 development build (Windows, MSVC): C++ Legacy suite 562,665 checks / 0 failures
(the one new check replaced "protocol 2 is refused" with "protocols 0 and 3 are refused"); Python suite
125 Legacy tests passed (unchanged), 1 skipped; `tools/legacy_regression.py`: the five v2.2.0 traces
verify and all 384 unique reference configurations are identical to the corrected v2.2.1 rows. The
v2.2.0 checkpoint check runs with the training extras (see the final verification report).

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
