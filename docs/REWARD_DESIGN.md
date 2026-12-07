# Reward design

Rewards are a training signal only. Match outcomes (`result`, `category`, statistics) are recorded
independently of any return.

## `reward_v1` (Legacy ruleset, unchanged)

`RewardConfig`: `win`, `loss`, `draw` (terminal, delivered once on natural termination) and optional
per-step weights on actual damage dealt, damage taken, knockdowns scored and the stamina change.
Default: terminal only (+1 / -1 / 0). It can also be used with the advanced ruleset.

## `reward_v2` (advanced ruleset)

`AdvancedRewardConfig` (version string `"reward_v2"`, `reward_from_dict({...}, "advanced")`):

| Weight | Default | Term per step for side i |
|---|---|---|
| `win`, `loss`, `draw` | 1, -1, 0 | terminal outcome, once, on natural termination |
| `damage_dealt`, `damage_taken`, `knockdowns`, `stamina` | 0 | as `reward_v1` (actual HP damage, including ground strikes) |
| `position` | 0 | shaping with the positional potential |
| `submission` | 0 | shaping with the submission potential |
| `gamma` | 1.0 | discount used in the shaping term |

Shaping: `F = gamma * Phi(s') - Phi(s)` with
`Phi = position * P(s, i) + submission * S(s, i)`:

- `P`: on the ground +v for the top fighter, -v for the bottom fighter, with v = 0.2 / 0.4 / 0.6 / 0.8 /
  1.0 for full guard / half guard / side control / mount / back control; in the clinch 0.3 x own control;
  standing 0.
- `S`: own active submission progress minus the opponent's.
- `Phi(terminal) = 0` on natural termination; on truncation `Phi` is kept (bootstrapping covers the tail).

Why potential-based: with `gamma = 1` the shaping of an episode that terminates sums to
`-Phi(s_0) = 0` (every match starts standing), so taking and losing positions repeatedly, cycling
sweeps and reversals, or starting and abandoning submissions cannot produce net reward; shaping only
moves reward earlier in time. This is checked by `test_reward_v2_terminal_once_and_shaping_telescopes`
(the summed shaping of a natural episode is 0) and `test_position_cycling_cannot_farm_shaping` (the summed
shaping over a cycling script equals the potential difference only). With `gamma < 1` the usual
potential-based-shaping guarantee for discounted returns applies instead.

Event counters (takedowns, advances, escapes, sweeps) are deliberately not rewarded directly: a counter
reward is farmable through cycles. Use the statistics for evaluation instead.

`MatchSession` reports `info["reward_components"]` (per side: `damage_dealt`, `damage_taken`,
`knockdowns`, `stamina`, `terminal`, `shaping`); returns are kept separate from match outcomes. The live
client computes the same rewards from the same observations and statistics (equality is tested).

No claim is made that these weights are good for learning; they are a documented, non-farmable starting
point. Manifests record the full reward configuration.
