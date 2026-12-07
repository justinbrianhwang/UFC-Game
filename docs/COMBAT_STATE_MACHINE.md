# Combat state machine (advanced ruleset)

This is the exact contract implemented in `src/MatchAdvanced.cpp`, `src/Fighter.cpp` (stance and feints)
and `include/AdvancedCombat.h` (constants). It applies only when `MatchConfig::ruleset` is
`Ruleset::Advanced` (`"advanced"`, ruleset version `advanced-1`). Under `Ruleset::Legacy` (the default)
none of it runs: the Legacy rules, random stream and per-step state hashes are those of v2.3.0
(checked by `advanced_tests` "legacy ruleset ignores advanced command fields" and the Legacy regression
suites).

## Time, order and randomness

- The external control step is 1/60 s; `Match::update` splits it into substeps of at most 1/120 s (as in
  Legacy). Within each substep the order is:
  1. both sides' commands are produced from the same pre-action state (AI or external);
  2. `advancedIntents` validates and filters both commands, then starts timed attempts for both sides;
  3. the Legacy command application, fighter update and strike resolution run;
  4. `advancedUpdate` resolves due attempts, submissions, held contests, the referee and placement;
  5. separation, facing, KO/TKO/submission checks and the round clock (Legacy order).
- Advanced decisions use their own random stream (`advRng_`, seeded from the match seed), never the
  Legacy stream. Exactly one uniform value is drawn per substep in which at least one timed attempt
  resolves, and both sides' resolutions in that substep use the same value. Held contests and
  submissions are deterministic.
- Nothing depends on which side submitted first or on the physical side: mirrored inputs give mirrored
  results (`advanced_tests` "physical-side symmetry").

## Shared relationship

One `AdvancedState` per match (never per fighter, so the two sides cannot disagree):

| Field | Meaning |
|---|---|
| `position` | `standing`, `clinch` or `ground` |
| `clinchControl` | -1..1, positive = side 0 controls the clinch (clinch only) |
| `ground`, `top` | ground position and the side on top; the other side is the bottom (ground only) |
| `progress[i]`, `progressAction[i]` | each side's held-transition progress 0..1 and the action it belongs to |
| `attempt[i]` | each side's timed attempt (action, elapsed, duration) |
| `recovery[i]` | lockout after a failed attempt |
| `submission` | kind (`choke` / `armbar`), attacker, progress 0..1 |
| `quiet` | seconds without a significant event (referee) |

Invariants (checked every step under random inputs for 24 seeds x 24,000 steps):
standing and clinch have no ground position, no top side and no submission; ground has a position and
`top` in {0, 1}; in clinch and on the ground the fighters are exactly 90 px apart; nobody leaves the arena
or passes through the other; health, stamina and progress stay in range; a submission exists only on the
ground; a feint never has an active window; the fight ends at most once and its result never changes.

## Actions and legality

`FighterCommand.grapple` holds one `GrappleAction` per step. Timed actions start when first requested in
a legal state; held actions act while they are requested every step. An action that is not legal in the
current state is tactically rejected: it has no effect, is counted in `rejectedActions` and produces an
`ActionRejected` event. It never mutates state and is not an error. A malformed value (outside the enum)
is treated as `none` here; the SDK rejects malformed input before it reaches the engine.

| Action | Kind | Legal when |
|---|---|---|
| `clinch_enter` | timed 0.25 s | standing, distance <= 150 px |
| `takedown` | timed 0.45 s (0.35 s from the clinch) | standing with distance <= 170 px, or clinch |
| `defend_takedown` | held | standing or clinch |
| `disengage` | held | standing (resists clinch entries) or clinch (break away) |
| `control` | held | clinch (gain control); ground top (advance position) |
| `sweep` | timed 0.5 s | ground bottom, full or half guard |
| `escape` | held | ground bottom, half guard, side control, mount or back control |
| `stand_up` | held | ground, either side, full or half guard |
| `ground_strike` | timed 0.22 s | ground top (any position), bottom in full guard |
| `choke` | held | ground top in back control or mount; bottom in full guard |
| `armbar` | held | ground top in mount or side control; bottom in full guard |
| `defend_submission` | held | only while the opponent's submission is active |

While a submission is active the attacker may only continue it and the defender may only defend
(`legalGrappleMask`). A fighter with an active attempt is committed: movement, strikes, specials and
dodges are ignored until it resolves. Stance switches and feints are legal only when standing.

Other command fields under the advanced rules:

| Field | Standing | Clinch | Ground |
|---|---|---|---|
| movement | normal | the clinch controller (control > 0.3) walks the pair at 60 px/s | ignored |
| strikes | normal | hook, uppercut, body punch; knee only with own control >= -0.3; kicks rejected | rejected (use `ground_strike`) |
| `attack = takedown` key | becomes `takedown` | becomes `takedown` | rejected |
| `attack = clinch` key | becomes `clinch_enter` | knee strike | rejected |
| special | strikes as Legacy; a grappling special becomes a takedown attempt with a 1.3 bonus (pays its cost and cooldown) | rejected | rejected |
| guard | normal | normal | bottom: reduces ground-strike damage to 45 % |
| slip / duck | normal | ignored | ignored |
| `switchStance`, `feint` | see below | rejected | rejected |

## Scores used by contests

`grapple(i) = grappling_i / 80 * (0.55 + 0.45 * stamina_i / 100)`; the bounded roll is
`r = 0.85 + 0.30 * u` with `u` uniform in [0, 1).

## Transition table

### Standing

| From | Event | Rule | To |
|---|---|---|---|
| standing | clinch entry resolves | success if `grapple(a) * cage * r > grapple(d) * disengage * dodge * striking * 0.85` (cage 1.1 if the defender's back is on the fence; disengage 1.6 if held; dodge 2.0 if dodging; striking 0.7 if the defender is in an attack's startup or active window); fails against a downed defender or beyond 170 px | clinch, control +-0.3 to the entering side |
| standing | entry fails | attacker locked out 0.35 s | standing |
| standing | takedown resolves | success if `grapple(a) * bonus * r > grapple(d) * sprawl * striking * wall * down` (sprawl 1.7 if `defend_takedown` is held; striking 0.6; wall 1.15 with the back on the fence; down 0.3 if knocked down); must be within 190 px | ground, attacker on top: half guard if the margin is >= 1.3, else full guard; defender loses 8 stamina |
| standing | takedown fails | attacker loses 8 stamina, locked out 0.5 s | standing |
| standing | both sides' takedown / clinch entries resolve in the same substep | scramble | clinch, neutral (0) |
| any | attacker hit (hit stun or knockdown) during its shot, entry or sweep | stuffed: attempt cancelled, counted as defended | unchanged |

### Clinch

| Event | Rule | Result |
|---|---|---|
| `control` held | `clinchControl += 0.5 * dt * (c0 * grapple(0) * pin0 - c1 * grapple(1) * pin1)`, pin = 1.3 if the opponent's back is on the fence | control shifts |
| `disengage` held | `progress += dt * (0.9 * (1 + 0.6 * max(0, own control)) * stamina factor - resist)`, resist = 0.35 * grapple(opponent) if the opponent holds `control`, else 0.08 | at 1: standing, 220 px apart |
| takedown from the clinch | as standing, attacker score x (1 + 0.6 * max(0, own control)) x 1.15 | ground, or failure: control moves 0.3 toward the defender |
| a fighter is knocked down | | standing |
| 12 s without a significant event | referee break | standing at the centre, 220 px apart |

### Ground

Positions, from the top fighter's view, in advancement order: full guard -> half guard -> side control ->
mount -> back control.

| Actor | Action | Rate (per s) or rule | Completion |
|---|---|---|---|
| top | `control` | `0.40 * grapple(top) - resist`, resist = 0.35 * grapple(bottom) while the bottom holds `escape`, else 0.08 | next position (not past back control) |
| top | `stand_up` (full / half guard) | `0.80 * stamina factor - 0.08` | standing |
| bottom | `escape` | `0.38 * grapple(bottom) - resist`, resist = 0.35 * grapple(top) while the top holds `control`, else 0.08 | back / mount / side control -> half guard; half guard -> full guard |
| bottom | `stand_up` (full / half guard) | `0.30 * grapple(bottom) * wall - resist` (wall 1.6 within 120 px of the fence) | standing |
| bottom | `sweep` (timed) | success if `grapple(b) * guard * r > grapple(t) * hold * striking * 1.05` (guard 1.0 full, 0.85 half; hold 1.2 if the top holds `control`; striking 0.7 if the top is winding up a ground strike) | roles swap, full guard; failure: bottom -6 stamina, top +0.25 advance progress |
| either | `ground_strike` (timed) | damage = base x power x stamina damage factor x defender's defence factor; base 3.5 / 4.5 / 5.5 / 7.0 / 6.0 for top in full guard / half / side / mount / back, 2.5 from the bottom; x0.45 if the defender holds guard (counted as blocked) | cancelled if the position changed during the wind-up or a submission is active |

Progress of an action resets when the fighter changes action and after every position change. If the top
and bottom complete in the same substep, neither transition happens (scramble, both progress 0).
Referee stoppage (TKO): 6 landed top ground strikes within 5 s while the bottom fighter is below 30 health
and does not answer (holding `escape` / `stand_up`, a sweep attempt or guard resets the count). A strike
that brings health to 0 is a KO. 18 s without a significant event on the ground: referee stand-up.

### Submissions

| Step | Rule |
|---|---|
| start | the attacker holds `choke` / `armbar` in a legal position with >= 15 stamina and no retry lockout; it pays 5 stamina; position progress stops |
| progress | `+ dt * (0.22 * grapple(a) * pos * hp - defence)`; pos: back choke 1.35, mount choke 1.15, mount armbar 1.15, side-control armbar 1.0, from guard 0.85; hp = 1 + 0.6 * (1 - defender health / 100); defence = 0.30 * grapple(d) while the defender holds `defend_submission`, else 0.04 |
| cost | attacker 7 stamina/s, defending defender 5 stamina/s |
| finish | progress reaches 1: the fight ends (Submission) |
| escape | progress back at 0 after 0.5 s: escaped. If the attacker was on top in mount, side control or back control this is a reversal: the defender ends on top in half guard |
| abandon | the attacker stops holding the action or runs out of stamina |
| retry lockout | after an escape or an abandoned attempt the attacker cannot start another submission for 2 s (the actions are illegal in the mask meanwhile). Added after a balance run showed elite grapplers looping on instantly escaped attempts (119 attempts in one fight). |

This is a game abstraction. It does not model injuries or medical outcomes.

## Stance and feints (standing only)

- Stance (Orthodox / Southpaw) is separate from the screen-facing direction; turning around never changes
  it. `switchStance` starts a 0.30 s switch (4 stamina). During the switch the fighter cannot strike, dodge
  or use a special and takes 15 % more damage. The stance flips when the switch completes.
- Lead-side techniques: jab, hook, low kick. Rear-side: cross, uppercut, body punch, middle kick, high kick.
  Same stances (closed): lead-side damage x1.06. Opposite stances (open): rear-side damage x1.08.
- `feint` with `attack` = a strike shows that strike's startup (at most 0.18 s), then 0.12 s of recovery.
  It never has an active window and never deals damage. Cost 2 stamina + 2 per feint in the last second;
  0.35 s cooldown. While it looks like a startup, the opponent can counter-hit it. It is revealed
  (`FeintRevealed` event) when the startup ends; until then an observer cannot tell it from a real attack.

## Rounds and the end of the fight

At the bell the referee stands both fighters up and an unfinished submission ends. Between rounds the
Legacy recovery applies. A submission finish, a KO, a referee stoppage or a decision ends the fight
exactly once; after that no advanced update runs.

## Judging (advanced)

The Legacy round score (damage + 2 x landed + 25 x knockdowns, ground strikes included) plus
`6 x takedowns + 5 x sweeps + 5 x reversals + 3 x advances + 2 x escapes + 3 x submission attempts +
8 x best submission progress + 0.25 x min(30 s, top time + clinch control time)`. Control time is capped
at 7.5 points per round, so position alone cannot outscore damage. The 10-point-must conversion (10-9,
10-8 when dominant) is unchanged. This is a simplified game scorecard, not the official professional
rules.
