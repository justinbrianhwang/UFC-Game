# Advanced combat (ruleset `advanced-1`)

The advanced ruleset adds stance switching, feints, a standing clinch, takedowns and their defence, five
shared ground positions, sweeps, escapes, stand-ups, ground strikes, choke and armbar submissions and cage
interaction. It runs in the same C++ core as everything else (game, headless `FightEnv`, Python bindings,
Gymnasium / PettingZoo, live server, parallel evaluation and replay); no rule is implemented in Python,
in the network layer or in rendering.

It is **opt-in**. `MatchConfig::ruleset` defaults to `Ruleset::Legacy`, which keeps the v2.3.0 rules,
random stream and state hashes exactly (Legacy traces, the 384-configuration reference benchmark and the
v2.2.0 checkpoint reproduce; see "Legacy isolation" below). Results of the two rulesets are not directly
comparable.

The exact transition table, legality, formulas and constants are in
[COMBAT_STATE_MACHINE.md](COMBAT_STATE_MACHINE.md); the constants live in `include/AdvancedCombat.h`.

## Overview

| Mechanic | What it does |
|---|---|
| Stance | Orthodox / Southpaw, independent of facing. 0.30 s switch (4 stamina) during which the fighter cannot strike and takes 15 % more damage. Closed stance favours lead-side techniques (x1.06), open stance rear-side techniques (x1.08). |
| Feints | Fake startup of a strike (max 0.18 s) and 0.12 s recovery, no damage, no active window, 2 stamina + 2 per recent feint, 0.35 s cooldown. Indistinguishable from a real startup until revealed; can be counter-hit. |
| Clinch | Timed entry (0.25 s) within 150 px; a control value contested by both sides; knees for the controlling fighter, short punches for both, no kicks; the controller walks the pair; disengage contest; referee break after 12 quiet seconds. |
| Takedowns | Timed shot (0.45 s, 0.35 s from the clinch) within 170 px; sprawl (held), striking during the shot, the cage behind the defender and grappling / stamina decide; strong takedowns land in half guard. Failed shots cost stamina and a 0.5 s lockout. |
| Ground | Full guard, half guard, side control, mount, back control with one shared top / bottom relationship. Top advances (passes) and strikes; bottom escapes, sweeps, stands up (faster near the fence) and strikes or submits from full guard. Referee stand-up after 18 quiet seconds. |
| Submissions | Choke (back control, mount, bottom full guard) and armbar (mount, side control, bottom full guard): progress against held defence, stamina cost, escape and reversal, abandonment. A game abstraction; no injury model. |
| Cage | Distance to the fence and "back to the cage" (70 px standing, 120 px on the ground) feed takedown defence, clinch control, clinch entry and the wall walk; time pinned on the fence is recorded. Fighters never leave the arena or pass through each other. |
| Rounds | At the bell the referee stands the fighters up; unfinished submissions end. KO, TKO (including a ground-and-pound referee stoppage), submission and decision end the fight exactly once. |
| Judging | Legacy round score plus effective grappling (takedowns, sweeps, reversals, advances, escapes, submission threat), with control time capped at 7.5 points per round. |

## Controls

The same buttons, mapped by position (`SimpleControls::advancedOverlay`, used for SIMPLE, versus,
gamepad and the PRO keyboard).

| Position | SIMPLE / gamepad | PRO keyboard |
|---|---|---|
| standing | GRAPPLE (neutral / forward / up): takedown; GRAPPLE + back / down: clinch entry; GUARD + GRAPPLE: switch stance; DASH + PUNCH / KICK: feint of that technique; GUARD + DOWN (hold): sprawl | T takedown, G clinch entry, Q switch stance, F (hold) + technique key: feint, Space + S: sprawl |
| clinch | hold GRAPPLE: control; hold GRAPPLE + back: disengage; GRAPPLE + forward / up: takedown; KICK: knee; PUNCH: hook (up: uppercut, down: body punch); GUARD + DOWN: defend takedown | hold E: control (+ A/D back: disengage); R + forward / W: takedown; technique keys as SIMPLE |
| ground, top | hold GRAPPLE: advance; + up: choke; + down: armbar; + back: stand up; PUNCH: ground strike | hold E (with W / S / back as SIMPLE); punch keys: ground strike |
| ground, bottom | hold GRAPPLE: escape; + up: choke; + down: armbar; + back: stand up; GRAPPLE + forward: sweep; PUNCH: ground strike (full guard); hold GUARD: cover up | hold E / R + forward: as SIMPLE; Space: cover up |
| opponent's submission | hold GRAPPLE or GUARD: defend | hold E or Space |
| own submission | keep holding GRAPPLE | keep holding E |

Legacy controls are unchanged under the Legacy ruleset. Key bindings for the SIMPLE buttons are the
existing ones (Settings -> Key bindings); the PRO keys are fixed. External agents use the same actions
through the SDK (action schema 2).

## Built-in (native) AI

`AdvancedAI` adds the advanced decisions on top of the Legacy `AIController` (which still chooses standing
strikes, guard, dodges and footwork):

- standing: takedown and clinch attempts by style (grapplers and wrestlers much more often), sprawls and
  disengages in reaction to a visible attempt after the difficulty's reaction time, occasional stance
  switches (counter / power strikers, all-rounders) and feints (counter strikers, pocket boxers,
  all-rounders, volume strikers);
- clinch: control, knees when in control, takedowns from control (grapplers) or disengaging (strikers);
- ground top: advance, ground strikes, chokes and armbars when the position allows (more readily against a
  tired or hurt opponent); strikers may stand up out of the guard;
- ground bottom: defend submissions, cover up against a visible ground strike, sweeps and guard
  submissions (grapplers), escapes and stand-ups.

Information access: like the Legacy native AI it reads both fighters directly (privileged, labelled as
such in evaluation); it never reads the opponent's submitted command for the current step, and it uses its
own seeded random stream.

## Legacy isolation

- New command fields (`switchStance`, `feint`, `grapple`) are ignored under the Legacy ruleset
  (`advanced_tests`: identical per-step state hashes with and without them over 4,000 random steps).
- New fighter fields and damage multipliers are inert unless the fighter's advanced flag is set by an
  advanced match; the Legacy random stream is never used by the advanced rules.
- Executed on this build: C++ Legacy suite 562,664 checks, 0 failures; Python suite 125 passed, 1 skipped;
  `tools/legacy_regression.py`: 5/5 v2.2.0 traces verify and 384/384 unique reference configurations are
  identical to the corrected v2.2.1 rows (the checkpoint check needs the training extras and is part of
  the final verification).

## Balance experiment (bounded, native AI)

`advanced_balance --seeds 4 --difficulty hard|normal` runs all 64 ordered roster pairings (both physical
sides) x 4 seeds per ruleset, both sides driven by the built-in AI. Raw output:
`release/v2.4.0-work/results/phase1/` (local; every run is kept). No match was excluded.

| | Legacy, Hard | Advanced, Hard | Legacy, Normal | Advanced, Normal |
|---|---|---|---|---|
| matches / natural completion | 256 / 100 % | 256 / 100 % | 256 / 100 % | 256 / 100 % |
| capped (900 s) | 0 | 0 | 0 | 0 |
| side 0 / side 1 / draw | 138 / 118 / 0 | 131 / 118 / 7 | 129 / 127 / 0 | 127 / 116 / 13 |
| KO / TKO / submission / decision | 233 / 0 / 23 / 0 | 175 / 0 / 42 / 32 | 238 / 2 / 16 / 0 | 166 / 2 / 33 / 42 |
| mean fight time | 63.0 s | 99.5 s | 51.5 s | 99.0 s |

Advanced, per finished match (Hard / Normal): takedown attempts 8.9 / 6.3, takedowns 1.40 / 1.99, clinch
entries 1.28 / 1.47, submission attempts 1.58 / 2.23, submission finishes 0.16 / 0.13, sweeps 0.39 / 0.48,
escapes 0.32 / 0.45, stand-ups 0.12 / 0.28, ground strikes landed 0.09 / 2.10, feints 0.88 / 0.49, stance
switches 0.40 / 0.39, time on top 38 s / 53 s (mostly side control and half guard; mount and back control
are rarely reached), referee breaks 0.43 / 0.67.

Change made from these runs (recorded, not hidden): the first run (`balance_*_s4.json`) and an SDK smoke
match between two elite grapplers showed a submission loop (119 attempts, 118 instant escapes, best
progress 0.007). A 5-stamina start cost and a 2 s retry lockout were added to the rules, and the native AI
now attempts submissions only with reasonable odds. Effect: submission attempts per match 2.84 -> 1.58
(Hard) and 4.11 -> 2.23 (Normal), finishes 0.156 -> 0.164 and 0.113 -> 0.129; the grappler mirror
regression test now sees 12 attempts in 18 fight minutes. The table above is the run after the change
(`balance_*_s4_v2_sublockout.json`).

Observations, not tuned away: at Hard most takedown attempts are sprawled (about 15 % succeed) and most
ground strikes are covered up, so ground-and-pound rarely decides fights; KO is still the most common
finish; submissions and decisions are much more frequent than under the Legacy rules. Side 0 / side 1
differences are within about 1.5 standard deviations of an even split for 256 matches. These are
properties of the built-in AI at these difficulties, not of skilled play.

## Presentation in the game

Everything in this section is drawn from the authoritative match state or its events; none of it changes
the simulation, consumes simulation random numbers or advances time.

* **Rules setting.** Settings -> RULES (CLASSIC / ADVANCED) applies to every offline mode (quick fight,
  versus, exhibition, tournament, championship, training). The profile stores `ruleset=advanced` only when
  it is set, so profiles of 2.3.0 load unchanged.
* **Poses.** Standing stance (lead side follows Orthodox / Southpaw, a short hop during a switch), shot and
  sprawl, clinch (controller's arms around the opponent's neck), the five ground positions with distinct top
  and bottom poses, ground strikes, choke and armbar, stand-up. They are drawn by the shared scene code, so
  the game, replays and the SDK's RGB observations show the same pose for the same state.
* **HUD.** Under the advanced rules the billing tag reads "... | ADVANCED RULES"; below it the position
  ("GROUND - P1 ON TOP: HALF GUARD"), each fighter's stance, the progress of a grappling effort, the
  submission bar and, for a solo player, a line of context-sensitive controls. The research HUD of RGB
  observations is separate (see VISUAL_OBSERVATIONS.md) and never shows hidden state.
* **Commentary** (Settings -> COMMENTARY: OFF / NORMAL / FREQUENT). One template line per important event
  (finish, knockdown, takedown, sweep, submission attempt or escape, position change, counter, round end),
  at most two lines per update, the most important first; lines of low importance are at least 1.6 s apart
  (0.8 s when FREQUENT); the same template is never repeated twice in a row. Templates are chosen by a
  separate stream seeded from the match seed. Every line names the event it comes from.
* **Finishing replay** (Settings -> FINISH REPLAY: OFF / SHORT / LONG). After a KO, TKO or submission the
  game re-simulates the recorded update stream of the fight (match seed, time steps and both sides'
  commands) in a separate match. It is shown only if the re-simulated final state hash equals the real one;
  then the last 1.8 s (LONG: 3.6 s) of fight before the finish play at 0.35x speed. Any key skips it. The
  real match, its result, statistics and the player's records are never touched; replays of traces, live
  sessions and very long fights (more than 30 minutes of updates) get no finishing replay.
* **Tactical analysis** (result screen, TAB). Striking (landed / thrown, accuracy, head / body / leg,
  damage, knockdowns, counters), grappling (takedowns landed / attempted / defended, time on top and bottom,
  advances, sweeps, escapes, ground strikes, submissions, time on top per ground position), health and
  stamina per fight second and a list of key events with their fight time. Under the classic rules the
  grappling part says that it is not available. No reasoning is invented: every number comes from the match
  statistics or the recorded series.

## Simplifications and limits

- One-dimensional arena; positions are abstract states, not body physics.
- The scorecard is a simplified game rule, not the official professional MMA rules.
- The numbers above are a small bounded experiment on one build; they describe the native AI, not
  optimal play.
