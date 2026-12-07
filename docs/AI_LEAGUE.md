# Local AI league

`ufc-league run league.toml --out DIR [--workers N]` (`ufc_env.league`).

```toml
format = "round_robin"            # or "knockout"
ruleset = "advanced"
seeds = [20000, 20001, 20002]
side_swap = true
max_steps = 12000
fighters_a = [7]
fighters_b = [1]

[participants.rule]
class = "ufc_env.zoo.baselines:RuleBasedAgent"
[participants.native_easy]
class = "ufc_env.agents:NativeAIAgent"
kwargs = { difficulty = "Easy" }
[participants.my_model]
model = "my-registered-model"      # from ufc-models
```

Every fixture is an ordinary evaluation schedule (`ufc-eval`): the same gameplay identities, duplicate
handling, side swaps, worker isolation, rows, traces and manifests. Participants may be rule-based, native
(privileged - label results accordingly), learned or external agents; mixing rulesets is impossible (one
`ruleset` per league). Optional keys `observation_mode`, `visual`, `perturbation`, `reward` and `rounds`
pass through to the evaluation.

## Round robin

All pairs, every seed, both physical sides. Output `league.json`:

- `standings`: per participant W / D / L over natural bouts, truncated and failed counts, points (win 1,
  draw 0.5), win rate with a 95 % Wilson interval (`null` with no natural bout);
- `head_to_head`: the matrix of W / D / L, truncated, failed, natural count, win rate and Wilson interval
  for every ordered pair;
- `elo`: initial 1000, K = 24, expected score 1 / (1 + 10^((Rb - Ra) / 400)), win 1, draw 0.5, loss 0,
  processed in schedule order (match id) so worker completion order never changes it (tested by reversing
  the rows); truncated and failed bouts excluded and counted;
- `ranking`: points, then Elo, then participant order - **`null` when there is no natural result at all**;
- `cycles`: triples A > B > C > A by head-to-head win rate, as candidates; `supported` only if every edge's
  lower Wilson bound is above 0.5. A small or noisy apparent cycle is not evidence of non-transitivity.

Elo summarises one schedule against a small opponent set; it is not a complete measure of strategic
strength and does not resolve cyclic matchups. Read it with the head-to-head matrix and its counts.

## Knockout

Participants in seeding order (power of two): 1 v N, 2 v N-1, ... Each tie is a series over the seeds
with side swap; more natural wins advance. A level series is extended with up to two extra seeds
(`extra_seeds`, default the two seeds after the largest listed one). Still level, or no natural result: the
tie is **unresolved** and the bracket stops there (`champion = null`, `complete = false`); no winner is
manufactured from draws, truncations or failures.

## Tests

`python/tests/test_v240_selfplay.py`: identical standings, Elo and ranking with 1 and 2 workers, failed
fixtures counted as failures and never as results, Elo independent of row order, knockout with only
truncated bouts ends unresolved after two extra seeds, knockout size validation.
