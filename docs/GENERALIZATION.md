# Generalization

Generalization conditions are ordinary benchmark conditions with a `partition` label
([BENCHMARK_PROTOCOL.md](BENCHMARK_PROTOCOL.md)). The SDK fixes the seed partitions; everything else is
declared in the protocol file before training.

| Axis | How to declare it |
|---|---|
| unseen random seeds | `seeds` from the test partition 20000..29999 (training uses 0..9999, validation 10000..19999; `ufc-zoo` and the examples enforce this) |
| unseen opponent policies | agents in the condition that were not training opponents (manifests list `training_opponents`) |
| unseen controlled fighters / opponent fighters / pairings | `fighters_a` / `fighters_b` of the condition's matchups vs the manifest's `fighters` |
| unseen custom fighters | custom fighter definitions not used in training ([CUSTOM_FIGHTERS.md](CUSTOM_FIGHTERS.md)) |

Rules: declare the train / validation / test split before training and do not tune on test results; keep
test policies frozen; avoid overlap through duplicated schedules (duplicate handling) or historical
checkpoints of the same run used as "unseen" opponents; report per condition and per opponent, never only an
average. Unseen seeds against the same training opponent are not evidence of strategic generalization.
Manifests record the seeds, opponents and fighters used in training so overlap can be audited.
