# Action schema 2 (advanced ruleset)

Machine-readable: [spec/action_schema_v2.json](spec/action_schema_v2.json) (`ufc_env.schema.action_spec(2)`).

## Training vector

`gymnasium.spaces.MultiDiscrete([3, 2, 2, 12, 3, 13, 2, 2])`; the first five dimensions are action
schema 1 unchanged.

| # | Dimension | Values | Kind |
|---|---|---|---|
| 0 | move | 0 back, 1 none, 2 forward (ego-centric) | held |
| 1 | guard | 0/1 | held |
| 2 | dash | 0/1 | held |
| 3 | strike | 0 none, 1..11 = jab, cross, hook, uppercut, body punch, low kick, middle kick, high kick, takedown key, clinch key, special | edge |
| 4 | dodge | 0 none, 1 slip, 2 duck | edge |
| 5 | grapple | 0..12 = none, clinch_enter, disengage, takedown, defend_takedown, control, sweep, escape, stand_up, ground_strike, choke, armbar, defend_submission | timed / held (see below) |
| 6 | stance_switch | 0/1 | edge |
| 7 | feint | 0/1: fake the technique selected in `strike` (the strike itself is not thrown) | edge |

No-op: `[1, 0, 0, 0, 0, 0, 0, 0]`. Dict form (ego-centric): the schema-1 keys plus `switchStance`,
`feint` and `grapple` (name such as `"takedown"` or integer 0..12). `FighterCommand` objects are accepted
as in schema 1.

Timed grapple actions (`clinch_enter`, `takedown`, `sweep`, `ground_strike`) start on the first step they
are requested in a legal state and then resolve on their own; held actions (`disengage`,
`defend_takedown`, `control`, `escape`, `stand_up`, `choke`, `armbar`, `defend_submission`) act for as
long as they are requested every step. The legality of every action per position and role, priorities
and the simultaneous resolution rules are in [COMBAT_STATE_MACHINE.md](COMBAT_STATE_MACHINE.md).

## Validation versus tactical availability

- **Invalid input** (wrong shape or dtype, out-of-range index, unknown grapple name, a non-finite
  `moveDir`, an unknown dict key - including schema-2 keys in a schema-1 session) raises
  `InvalidActionError` before the step and nothing changes (in `MatchSession` this fails the episode
  as before).
- **Tactically unavailable** actions (illegal for the position, out of range, during a lockout, not
  enough stamina, a feint with no strike) are valid input: the engine ignores them without changing
  state, counts them in `rejected_actions` and emits `ActionRejected`.

## Action mask

`MatchSession.action_mask(side)`, `info["action_mask"]` in `UFCGymEnv` (reset and step): a boolean array
with one entry per value of every dimension, concatenated (39 values; schema 1: 22, all true). Only the
`grapple` and `stance_switch` dimensions are ever restricted, computed from public state (position, role,
distance, an active submission, the submission retry lockout, whether a switch can start). The mask is
**advisory**: choosing a masked value is a tactical no-op, not an error. A policy that does not consume the
mask is not mask-aware; the stock SB3 PPO examples do not consume it.

## Simultaneity

Both sides' actions are validated, then applied together in one 1/60 s step computed from the same
pre-action state; the order in which they were submitted never matters.
