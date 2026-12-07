# Benchmark protocol

`ufc-bench plan BENCH.toml` (conditions and job counts, nothing runs) and
`ufc-bench run BENCH.toml --out DIR [--workers N]` (`ufc_env.benchmark`). Example:
[examples/benchmark_v240_smoke.toml](../examples/benchmark_v240_smoke.toml).

## Structure

- `[protocol]`: `name`, `version`, `focus` (the agent the comparisons are about), `smoke` (default true:
  results are labelled "smoke / infrastructure check"), `label`, free-text `partitions`.
- `[base]`: an ordinary evaluation configuration ([EVALUATION](SDK.md) keys: `ruleset`, `agents`,
  `matchups`, `seeds`, `side_swap`, `max_steps`, `reward`, `observation_mode`, `visual`, `perturbation`, ...).
- `[[conditions]]`: `name`, `kind` (`clean`, `robustness`, `generalization`, `adaptation`), optional
  `overrides` (merged into the base; `perturbation` and `visual` replace whole tables), `partition`,
  `description`; robustness: `baseline` (an earlier condition); adaptation: `switch_step`, `control`.

Every condition runs on the canonical evaluator, so it inherits gameplay identities (the ruleset, the
observation mode and any perturbation are part of them), side-swapped pairs, duplicate handling (timing
repeats never count as gameplay), worker isolation and deterministic schedules. Output: one evaluation
directory per condition and `benchmark.json` (protocol, metrics version `metrics_v2`, per-condition summaries
by agent / opponent / fighter, finish methods, grappling metrics, efficiency, comparisons).

## Profiles and tracks

Keep incompatible results apart: one `ruleset` per benchmark (Legacy and advanced are separate tracks);
the observation mode is part of each condition; privileged agents (native AI) are references, not
equal-information competitors; a catalogue policy (DQN) is compared only on the matched-action track
(`ufc_env.zoo.baselines:CatalogueRandomAgent` is the catalogue counterpart of the random baseline). Record
training compute separately: equal interaction budgets are not equal compute.

## Comparisons

- **Robustness** (`kind = "robustness"`): fixtures matched by (agents, fighters, root seed, side) between the
  perturbed condition and its clean `baseline`; focus-agent score per natural bout (W 1, D 0.5, L 0); clean
  and perturbed means, absolute and relative change, paired difference with a bootstrap interval over
  fixtures, and both conditions' natural / truncated / failed counts. A zero perturbation reproduces the clean
  condition exactly (tested). See [ROBUSTNESS.md](ROBUSTNESS.md).
- **Adaptation** (`kind = "adaptation"`): the opponent switches policy at a fixed step chosen in advance
  (`ufc_env.zoo.baselines:SwitchingAgent`; never in reaction to the outcome). The condition is run a second
  time truncated at `switch_step`; because the simulation is deterministic the first `switch_step` steps are
  identical, so the pre- and post-switch segments of each fixture are exact. Reported: the focus agent's
  damage differential (dealt minus taken) per minute before and after the switch, against the switching
  opponent and against the `control` condition (no switch, split at the same step), with bootstrap intervals;
  bouts that ended before the switch are excluded and counted. "Effective response" is defined in advance as
  a better post-switch differential than against the control; a change of behaviour alone is not adaptation.
- **Generalization** / **clean**: summaries with the `partition` label. See [GENERALIZATION.md](GENERALIZATION.md).

## Efficiency

Per condition: matches, wall time, matches/s, simulation steps/s, latency (mean of per-match means, the 95th
percentile of per-match 95th percentiles - labelled as such, not a pooled percentile - and the maximum).
Rendering, inference and simulation time for image policies: see [VISUAL_OBSERVATIONS.md](VISUAL_OBSERVATIONS.md)
and [PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md).

## Statistics

Win rates use natural bouts only, with Wilson 95 % intervals (normal-approximation score interval, assumes
independent bouts). Paired and cluster bootstraps resample whole fixtures or clusters (`ufc_env.metrics.
bootstrap_ci(values, clusters)`), so repeated evaluations of one checkpoint and side-swapped pairs are not
treated as independent. With few fixtures intervals are wide or degenerate; a non-significant difference is
not evidence of equivalence. Variability across independently trained policies (training seeds) is separate
from uncertainty conditional on one checkpoint: run each training seed as its own agent and report the mean
and standard deviation across them. Analysis rules (focus agent, baseline, switch step, partitions) are part
of the protocol file, fixed before running. Original rows are never modified.

## Executed smoke run (this build)

`ufc-bench run examples/benchmark_v240_smoke.toml --workers 4` (Windows, CPU; local raw output
`release/v2.4.0-work/results/phase6/bench_smoke_1/`): 7 conditions, 64 bouts plus 12 pre-switch bouts, all
natural. The public rule-based agent won every bout against native Easy in all conditions (clean, state
noise + dropout, 6-step observation delay, unseen seeds, unseen fighters 0 v 6) and every bout against native
Hard; robustness changes were therefore 0 - this says the native AI is weak against this simple script,
not that the rule-based agent is robust. Adaptation: 4 of 6 bouts ended before the switch (step 1800); for the
2 remaining fixtures the damage differential per minute went from 67 to -104 against the switching opponent
and from 55 to 32 against the control; two fixtures are far too few for any conclusion (degenerate
intervals). Throughput 1.0-2.2 matches/s with 4 workers. This is an infrastructure check, not a result.
