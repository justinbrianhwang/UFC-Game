# Metrics (`metrics_v2`)

Implemented once in `ufc_env/metrics.py` and `ufc_env/evaluation.py` (`compute_summary`); summaries,
benchmarks, leagues and the dashboard all use them, so they cannot disagree. Every summary records
`metrics_version`. Legacy definitions (`metrics_v1`) are unchanged; advanced-ruleset rows add a `grappling`
block per agent.

## Rules

- Counts come from the engine's authoritative statistics (`FightStatistics`, `GrapplingStats`), updated once
  per state transition - never per frame, per substep or per delivered message - so retries and duplicated
  events cannot double count.
- Rates state numerator and denominator; a zero denominator gives `None` ("n/a"), never 0.
- Outcomes: win rate = wins / natural bouts; draws are not wins; truncated and failed bouts are counted
  separately and never become results.
- Damage: `damage_dealt` is actual HP removed from the opponent (including ground strikes); `calculated
  _damage_dealt` is the attack damage computed before health clamping (it includes overkill); round healing is
  not damage.

## Striking (unchanged from 2.3.0)

Attempts (strikes and grappling strikes started), landed, accuracy = landed / attempts, head / body / leg
landed, knockdowns scored, counter hits, perfect dodges, damage dealt / taken, final health and stamina,
finish methods (KO, TKO, submission, decision, draw), fight duration.

## Grappling (advanced ruleset)

| Metric | Definition |
|---|---|
| clinch attempts / entries / entry rate | timed clinch entries started / that produced a clinch |
| clinch control seconds | clinch time with own control > 0.3 |
| clinch breaks | own disengages that completed |
| takedown attempts / landed / success rate | shots started / that put the opponent down |
| takedown defence rate | opponent's takedowns this fighter stopped (sprawl or by striking the shooter) / opponent's takedown attempts |
| sprawl attempts | opponent shots met with a held `defend_takedown` |
| top / bottom seconds, by position | ground time in each role and each of the five positions |
| advances (and attempts) | completed position advancements (guard passes and beyond) / held advance efforts started |
| sweeps (and attempts, rate) | reversals from the bottom of full or half guard |
| reversals | getting on top by escaping a submission from mount, side control or back control |
| escapes (and attempts, rate) | bottom position improvements |
| stand-ups (and attempts, rate) | returns to standing from the ground |
| ground strikes attempted / landed / damage | timed ground strikes; a blocked strike is attempted but not landed |
| submission attempts / finishes / finish rate | submissions started / that ended the fight |
| submission escapes / escape rate | opponent submissions escaped / opponent submission attempts |
| max submission progress | best progress of any own attempt (0..1) |
| feints, stance switches, rejected actions, cage pinned seconds | as named |

An attempt is not an opportunity: positions where an action was legal but not tried are not counted.
Positional time is not damage or submission threat; report them separately.

## Verification

`test_v240_benchmark.py` checks the definitions on a hand-computed fixture (including zero denominators)
and that Legacy rows produce no grappling block; `advanced_tests` checks the engine counters on scripted
bouts (each attempt and success counted exactly once).
