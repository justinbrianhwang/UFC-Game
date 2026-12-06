# v2.1.0 content update: adaptive vs fixed

Measured with MSVC 2022 Release, core only, at 60 Hz with explicit nonzero seeds.
Damage, attack data, fighter stats, and specials are unchanged. The old baseline
experiments remain below for comparison: **all 65 printed baseline lines match
the v2.0.2 full-run output exactly** after routing eligible forward-order bouts
through `simulateBout`. Swapped seed streams and telemetry retain their original loops.

The full v2.1.0 run has **24,320 fights**: the original 13,760 plus 2,240 adaptive
roster bouts, 4,480 mixed adaptive/fixed bouts, and 3,840 habit-bot bouts. Quick mode
has 2,176 fights. No fight reached the 240-second cap. Full standard experiments use
40 seeds per roster pairing and corner order; quick mode uses four. Both adaptive
assignments are tested in mixed bouts, so roster identity and corner are balanced.
Both variants use identical seed streams against each bot. Bot comparisons use
320 seed-pair clusters, averaging the two corners before computing the paired CI.

| Hard AI experiment | Fixed win-equivalent | Adaptive win-equivalent | Change |
| --- | ---: | ---: | ---: |
| Adaptive versus fixed, 4,480 bouts | 49.6% | 50.4% | Adaptive descriptive Wilson interval: 48.9-51.8% |
| Versus jab masher, 640 bouts/variant | 89.5% | 98.3% | +8.8 pp; paired 95% CI +5.6 to +11.9 |
| Versus turtle, 640 bouts/variant | 100.0% | 100.0% | 0.0 pp; ceiling in this probe |
| Versus high-kicker, 640 bouts/variant | 40.0% | 70.6% | +30.6 pp; paired 95% CI +25.1 to +36.1 |

Masher counter hits increased **1,469 -> 4,190**; high-kicker counter hits increased
**1,137 -> 2,556**. Mean fighting durations, fixed -> adaptive: masher 52.3 -> 58.2 s,
turtle 116.4 -> 108.4 s, high-kicker 37.3 -> 42.5 s. The masher regression test also
uses 16 matched seeds and records **57 -> 124** counters. The turtle probe holds
guard without throwing attacks; zero counter hits and a saturated win rate are
expected. Its duration gives useful additional evidence about guard punishment.

Equal Hard versus equal Hard, with adaptation off on both sides versus on on both
sides (560 bouts per fighter per variant, 2,240 distinct bouts per variant):

| Fighter | Fixed | Adaptive | Delta, percentage points |
| --- | ---: | ---: | ---: |
| Topuria | 46.4% | 50.8% | +4.4 |
| McGregor | 62.1% | 56.4% | -5.7 |
| Poirier | 52.9% | 52.1% | -0.7 |
| Volkanovski | 44.1% | 49.6% | +5.5 |
| Holloway | 58.9% | 57.9% | -1.1 |
| Gaethje | 48.8% | 53.0% | +4.3 |
| Oliveira | 42.1% | 37.1% | -5.0 |
| Makhachev | 44.6% | 42.9% | -1.7 |

Deltas are computed before rounding. The maximum absolute shift is **5.7 pp**;
mean absolute shift is about **3.5 pp**. Adaptation causes modest roster shifts,
not identical matchup outcomes; this sample does not prove statistical equivalence.
The old fixed roster itself is not perfectly balanced. Mixed-bout Wilson intervals
are descriptive because repeated roster/seed combinations are correlated. Results
against repetitive probes do not establish superiority against diverse humans or
learned agents. Use the full run for roster interpretation, not the four-seed smoke run.

The final quick smoke run also passed with no caps: adaptive versus fixed 52.7%;
fixed -> adaptive wins against masher 90.6 -> 100.0%, turtle 100.0 -> 100.0%, and
high-kicker 34.4 -> 65.6%. Its roster estimates use only 56 bouts per fighter and
include a -25.0 pp McGregor shift, versus -5.7 pp in the full sample; this is why
the full run is the reported roster comparison.

The probes in `tools/ScriptedBots.h` use the v2.0.2 human bot's 18-frame input cadence.
The checked-in v2.0.2 source contained mixed SIMPLE and survivor bots, not separate
masher/turtle/high-kicker implementations; these three probes are explicit new
policies rather than undocumented changes to the historical bots.

Adaptation uses six reads with a 20-second half-life, six seconds of observation,
and four starts for attack-based reads. Linear strength ramps are repeat .45-.85
(at least 15 attacks/min), guard .35-.80, high kicks .25-.65, retreat .55-.95,
dodges 12-30/min, grapples .30-.70. Difficulty factors are .25/.55/.80/1.00;
only scaled reads >= .15 are active. See [RESEARCH.md](RESEARCH.md) for the full
behavior rules, confidence decay, event/stat mapping, and reproducibility limits.

Validation: MSVC `/W3` build succeeded without warnings; the logic suite and CSV
demo passed. GCC was not available in this environment and WSL access was denied,
so a GCC execution is not claimed. No raylib, game build, `build/`, or `build-linux/`
was needed for these checks.

## Historical v2.0.2 core verification and balance

Measured with MSVC 2022 Release, without raylib. No damage formulas, attack data,
fighter stats, special numbers, or AI policy/parameters changed. This pass fixes
persistence and symmetric contact resolution, implements duration reporting, and
verifies existing input behavior. Historical results are retained for context;
the changed contact resolution and random-stream schedule mean they are not a
controlled before/after comparison with this pass.

## Reproduce

```powershell
$cmake = 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
& $cmake -S . -B build-core -G 'Visual Studio 17 2022' -A x64 -DUFC_BUILD_GAME=OFF
& $cmake --build build-core --config Release
build-core/Release/logic_tests.exe
build-core/Release/balance_sim.exe
# Smoke run only:
build-core/Release/balance_sim.exe --quick
```

The full run contains **13,760 fights**: 2,240 roster matchups, 2,560 difficulty
mirrors, 640 Hard corner mirrors, 3,200 simple-human corner fights, 2,560 equal-AI
telemetry fights, and 2,560 defensive-survivor fights. Standard experiments use
40 seeds per corner order. The simple-human experiment uses 200 per fighter per
corner, or 1,600 seed pairs overall. Quick mode uses four throughout (1,120 fights).

Both controllers observe the same pre-update state and submit commands at 60 fps
in versus mode; Match resolves 120 Hz substeps. Controllers advance only during
fighting. This compares controllers at a common sampling rate; the game's
internal AI normally samples at 120 Hz. Three rounds last 60 simulated seconds
each (the displayed clock scales this to five minutes). A 240-second simulation
cap includes intros and breaks; capped fights are errors, never draws.
**No cap was reached.** Duration comes from `Match::fightSeconds()`.

Controller seeds follow fighters when corners swap. Statistical experiments use
independent contact streams in the two orders (`seed` and `seed + 100000000`).
Exact reflection with a common seed is tested separately in logic_tests. Both
orders are actually simulated, not produced by complementing a single result.

Win rates give draws half a win. Per-corner rate CIs are approximate 95% Wilson
intervals. A corner difference is left minus right in percentage points, with
CI = mean paired difference +/- 1.96 times its seed-pair standard error. With
1,600 independent pairs, the worst-case normal-approximation half-width is 4.91
points, meeting the requested +/-5-point precision. Hard mirror CIs use the
mean of the two actual P1 outcomes per seed pair and its standard error. Final-
bell CIs conservatively count each seed pair as one observation (320, not 640).
Intervals are pointwise, without a multiple-comparison correction.

## Roster and difficulty results

| Fighter | v2.0.0 baseline | v2.0.1 | v2.0.2 |
| --- | ---: | ---: | ---: |
| Topuria | 68.4% | 45.4% | 46.4% |
| McGregor | 43.6% | 59.1% | 62.1% |
| Poirier | 49.6% | 54.1% | 52.9% |
| Volkanovski | 53.0% | 47.0% | 44.1% |
| Holloway | 87.3% | 54.5% | 58.9% |
| Gaethje | 34.8% | 49.3% | 48.8% |
| Oliveira | 41.8% | 46.4% | 42.1% |
| Makhachev | 21.4% | 44.3% | 44.6% |

| Metric | v2.0.0 baseline | v2.0.1 | v2.0.2 |
| --- | ---: | ---: | ---: |
| Easy vs Normal | 18.8% | 12.5% | 13.1% |
| Normal vs Normal | 46.4% | 49.8% | 51.4% |
| Hard vs Normal | 75.0% | 82.2% | 83.1% |
| Champion vs Normal | 79.8% | 94.4% | 94.4% |
| Hard mirror P1 rate | 59.4% | 52.0% | 49.4% |
| Roster KO/TKO/SUB rate | 100.0% | 100.0% | 100.0% |
| Roster round-one finish rate | 96.0% | 56.2% | 54.2% |
| Roster average fighting time | 31.5 s | 61.0 s | 61.6 s |

Overall roster rates exclude mirrors. The difficulty ladder remains increasing
for every fighter. McGregor's 62.1% is above the previous 40-60% overall band;
this verification pass does not tune it back into a target range. Individual
matchups remain uneven. The full current matrix appears below.

## Input buffer verification

Scripts run SimpleControls + Match at 60 fps and feed every AttackStarted event
back to the relevant controller, as the front-end must do.

- Repeated punches in one recovery create exactly one follow-up. Continued
  neutral chains start Jab, Cross, Hook without skipped steps.
- Jab, then forward+punch in recovery starts Cross; back+punch starts Hook;
  down+punch starts BodyPunch; up+kick starts HighKick. Both sides are tested.
- Technique is decided at the action press. Neutral punch followed by down
  during the buffer window leaves the queued Cross unchanged. Direction alone
  does not rewrite the technique. This is explicitly documented in the test.
- **Latest press wins:** BodyPunch then Hook queues Hook; reversing the presses
  queues BodyPunch. This was already the policy and is unchanged. There is one
  0.3-second buffer slot; early inputs can expire during long recoveries.
  SIMPLE advances on a matching actual start, not rejected/replaced presses.

No unexpected buffer behavior required changes to SimpleControls or the buffer.

## Left/right fairness

The exact mirror test covers all eight identical-fighter matchups with 30-second
scripts, common seeds, mirrored positions around x=960, and mirrored directions.
After every frame, health, stamina, and mirrored position must agree within
0.001, and per-side combat event counts must match. It also exchanges two
different scripts between corners and compares the reflected matches. A double-
KO regression requires a draw and one landed strike for each side. All pass.

Three remaining order/precision problems were fixed:

1. The second simultaneous attack could use stamina already depleted by the
   first body hit, or disappear on knockdown/KO. Match now snapshots both outgoing
   attacks before contact; real defenders each receive one pre-contact hit.
   Incoming combo interruption precedes credit for either outgoing hit.
   Simultaneous terminal results are draws.
2. Random draws assigned by side broke exact stochastic reflection. Contacts in
   one substep now share a roll. Each move's marginal knockdown/submission chance
   is unchanged, but simultaneous stochastic outcomes are correlated. This is
   an intentional resolution rule, not a damage or special-number change.
3. World-coordinate float updates drifted differently across x=1024. Movement
   now rounds symmetrically about the arena centre on a 1/4096-pixel grid. Maximum
   rounding per step is below 0.00013 pixels; movement speeds are unchanged.

The internal AI now observes the state before P1's command is applied, avoiding
a preview of P1's current-substep attack/movement.

Hard AI mirrors, 80 actual fights / 40 seed pairs per fighter:

| Fighter | P1 win-equivalent rate | 95% CI |
| --- | ---: | ---: |
| Topuria | 48.8% | [41.3, 56.2] |
| McGregor | 43.1% | [34.4, 51.9] |
| Poirier | 50.0% | [42.2, 57.8] |
| Volkanovski | 51.2% | [45.7, 56.8] |
| Holloway | 48.8% | [43.2, 54.3] |
| Gaethje | 54.4% | [47.8, 60.9] |
| Oliveira | 47.5% | [39.7, 55.3] |
| Makhachev | 51.2% | [48.8, 53.7] |
| Overall | 49.4% | [47.0, 51.8] |

The simple-human bot uses SIMPLE buttons with action opportunities every 18
frames (3.33/s): neutral chains, occasional body punches/kicks/specials, and range
closing. It guards 15 frames (250 ms) after observing a wind-up, for 450 ms.
Guarding/low stamina suppress attack presses; it retreats below 25 stamina.
This is a reproducible script, not measured human skill; opportunities do not
necessarily start attacks. It fights the same roster fighter at Normal.

| Fighter | Human left win %, 95% CI | Human right win %, 95% CI | Left-right points, 95% CI |
| --- | ---: | ---: | ---: |
| Topuria | 92.0 [87.4, 95.0] | 92.5 [88.0, 95.4] | -0.5 [-3.1, 2.1] |
| McGregor | 77.5 [71.2, 82.7] | 77.5 [71.2, 82.7] | 0.0 [-3.9, 3.9] |
| Poirier | 90.0 [85.1, 93.4] | 93.5 [89.2, 96.2] | -3.5 [-6.4, -0.6] |
| Volkanovski | 75.0 [68.6, 80.5] | 75.0 [68.6, 80.5] | 0.0 [-2.0, 2.0] |
| Holloway | 84.0 [78.3, 88.4] | 85.0 [79.4, 89.3] | -1.0 [-4.4, 2.4] |
| Gaethje | 95.5 [91.7, 97.6] | 95.5 [91.7, 97.6] | 0.0 [-1.4, 1.4] |
| Oliveira | 32.5 [26.4, 39.3] | 37.0 [30.6, 43.9] | -4.5 [-10.8, 1.8] |
| Makhachev | 57.5 [50.6, 64.1] | 58.5 [51.6, 65.1] | -1.0 [-4.9, 2.9] |
| Overall | 75.50 [73.33, 77.54] | 76.81 [74.68, 78.81] | -1.31 [-2.58, -0.05] |

The overall interval narrowly excludes zero: this is a small measured left
shortfall, not proof of zero statistical bias. Its entire CI lies within +/-5
points. Common-seed logic tests show no processing-order asymmetry for their
scripts; independent contact streams add sampling variation. Poirier's pointwise
interval also excludes zero, but eight comparisons and one seed schedule do not
establish a general per-fighter bias.

## Why did every AI fight end by stoppage?

The separate telemetry experiment has 640 fights per difficulty. Every roster
fighter faces the other seven on a fixed rotating schedule, in both corners.
Rates are pooled **per fighter-minute of fighting**, not per match-minute.
Attempts include grapples and each special step; landed strikes exclude blocks;
damage includes chip. Guard and stamina are sampled after each 60 Hz frame and
weighted by fighting time. First KD is conditional on a knockdown occurring;
the count is shown so censoring is visible.

| Difficulty | Attacks/min | Guard time | Avg stamina | Landed/min | Damage/min | First KD, seconds (fights) | Avg duration |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Easy | 16.5 | 5.2% | 93.0 | 10.8 | 107.1 | 23.4 (391) | 48.3 s |
| Normal | 19.6 | 7.1% | 91.0 | 9.4 | 104.2 | 25.4 (365) | 49.6 s |
| Hard | 21.8 | 8.9% | 89.4 | 6.6 | 90.3 | 30.5 (312) | 60.6 s |
| Champion | 24.3 | 10.6% | 87.0 | 5.8 | 92.1 | 30.9 (291) | 59.0 s |

| Difficulty | KO | TKO | SUB | Decision | Draw | End rounds 1 / 2 / 3 | Final bell |
| --- | ---: | ---: | ---: | ---: | ---: | --- | ---: |
| Easy | 599 | 15 | 26 | 0 | 0 | 525 / 115 / 0 | 0/640 |
| Normal | 593 | 12 | 35 | 0 | 0 | 534 / 106 / 0 | 0/640 |
| Hard | 590 | 5 | 43 | 0 | 2 | 361 / 279 / 0 | 0/640 |
| Champion | 615 | 0 | 24 | 0 | 1 | 391 / 249 / 0 | 0/640 |

These Draws are simultaneous early finishes, not decisions at the bell. Of 2,560
fights, 2,557 ended KO/TKO/SUB (99.88%), three were early draws, and none reached
round three. The 95% final-bell interval is [0, 1.2]% per difficulty. The separate
roster-matrix experiment still has 100% KO/TKO/SUB finishes.

The defensive survivor guards inside 240 pixels, backs off inside 270, drops
guard at range to recover, and slips head/grapple threats after six frames
(100 ms) with stamina above 30. This is deliberately more practiced defense than
the simple-human bot, not a claim about novice reactions. Every 2.5 seconds it
considers a jab, only above 65 stamina, while actionable, within 155 pixels,
and during opponent recovery. It uses SIMPLE translation and actual start
feedback. There are no health/stamina edits, damage scaling, or AI weakening.

| Opponent | Reaches final bell | 95% CI | Avg duration | Survivor guard | Survivor stamina | Survivor attacks/min |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Easy | 636/640 (99.4%) | [97.8, 99.8]% | 179.9 s | 91.3% | 98.6 | 1.5 |
| Normal | 632/640 (98.8%) | [96.8, 99.5]% | 179.9 s | 90.0% | 98.2 | 1.8 |
| Hard | 582/640 (90.9%) | [87.3, 93.6]% | 179.0 s | 89.0% | 97.9 | 2.1 |
| Champion | 556/640 (86.9%) | [82.7, 90.1]% | 176.1 s | 87.6% | 97.3 | 2.4 |

| Opponent | KO / TKO / SUB / Decision / Draw | End rounds 1 / 2 / 3 |
| --- | --- | --- |
| Easy | 4 / 0 / 0 / 636 / 0 | 0 / 0 / 640 |
| Normal | 8 / 0 / 0 / 630 / 2 | 0 / 0 / 640 |
| Hard | 58 / 0 / 0 / 580 / 2 | 0 / 0 / 640 |
| Champion | 84 / 0 / 0 / 555 / 1 | 0 / 4 / 636 |

**A defensive/stamina strategy can survive three rounds.** Guarding, retreating,
and sparse attacks turn 0% final bells in equal-AI fights into 86.9-99.4% against
the survivor. The equal-AI data suggest repeated close-range exchanges and short
reactive guard holds explain the all-stoppage pattern: each fighter deals
90-107 damage per simulated minute and lands 5.8-10.8 unblocked attacks while
guarding only 5-11% of the time. Average stamina remains 87-93, so these results
do not point to uncontrolled exhaustion. Stronger AI defense reduces unblocked
connections but does not offset sustained damage for three rounds.

The AI is aggressive relative to the survivor and does not prioritize reaching
the bell. These results do **not** establish that it is too aggressive for human
players: even the simple bot wins about 76% at Normal, with large roster variation.
No AI behavior was changed to force decisions. Human playtest durations,
decisions, quits, and player reports are still needed before behavior tuning.

## Persistence, duration, and verification

- Load now distinguishes NotLoaded, NoFile, Loaded, RestoredFromBackup, and
  Corrupt. Corrupt resets records and settings, renames every damaged existing
  file with local-time `.corrupt-YYYYMMDD-HHMMSS` and collision suffixes `-2`,
  `-3`, etc., and records successful destination paths as UTF-8. Move failure
  keeps Corrupt without falsely listing a quarantined path.
- Parsing requires `version=1`, newline-terminated records, and printable text
  (plus tab/CR/LF). Empty, versionless, binary, invalid-field, and mid-line-cut
  files fail. Unknown printable keys remain ignored. Older eight-field history
  loads with seconds=0. Without a checksum or required record count, a cut exactly
  at a complete line boundary cannot be distinguished from an older short file.
- `fightSeconds()` advances only in Fighting, freezes after the result, resets
  on restart, and supplies `MatchResult::totalSeconds`. `recordFight()` persists
  duration in the trailing history field. Average duration includes older zeros;
  `decisionsInHistory()` counts Decision/Draw as the header requires, including
  the exceptional simultaneous-finish Draw.
- Tests cover every status, two corrupt files, unchanged quarantine bytes after
  subsequent saves, Unicode paths using escapes, empty/unreadable entries, rename
  failure, collisions through `-3`, old history, duration across intros/breaks/
  KO/final bell/restart, and the input/mirror scripts above.
- **526,593 checks pass.** MSVC /W3 Release builds without compiler warnings.
  Changed C++ source is ASCII and uses C++17. GCC/Clang were not found in accessible
  compiler locations; WSL enumeration returned access denied. GCC -Wall could
  not be verified here and is not claimed.

Only `src/PlayerProfile.cpp`, `src/Match.cpp`, `src/Fighter.cpp`,
`tests/logic_tests.cpp`, `tools/balance_sim.cpp`, and this document were changed
by the core pass. `build/` and `build-linux/` were not touched. Parallel front-end
and header edits were preserved.

## Front-end integration

Feed every side's `AttackStarted.attack` to its own SimpleControls and reset on
match transitions. Set `FightReport::seconds = match.result().totalSeconds` for
finished records; use `match.fightSeconds()` for abandoned/restarted playtest
logs. These are simulated seconds, not the five-times-scaled display clock.

Inspect `loadStatus()` even when load returns false. NoFile is normal first
launch; Corrupt needs the reset/recovery notice and actual `quarantinedFiles()`
paths. The list can be empty if moves fail; do not claim preservation then.
`loadedFromBackup()` remains available. Corrupt resets settings too. The supplied
v2.0.2 header contract is implemented without editing either header.

## Historical v2.0.0 baseline output


```text
Fixed seeds; dt=1/60; 40 seeds per corner order; draws count as half wins.
Hard vs Hard (row win %, excluding mirrors from overall)
      Fighter      0      1      2      3      4      5      6      7 Overall
      Topuria      -   66.2   81.2   52.5   16.2   88.8   77.5   96.2    68.4
     McGregor   33.8      -   62.5   32.5   41.2   40.0   38.8   56.2    43.6
      Poirier   18.8   37.5      -   42.5    8.8   70.0   76.2   93.8    49.6
  Volkanovski   47.5   67.5   57.5      -   13.8   43.8   58.8   82.5    53.0
     Holloway   83.8   58.8   91.2   86.2      -   96.2   96.2   98.8    87.3
      Gaethje   11.2   60.0   30.0   56.2    3.8      -   23.8   58.8    34.8
     Oliveira   22.5   61.2   23.8   41.2    3.8   76.2      -   63.8    41.8
    Makhachev    3.8   43.8    6.2   17.5    1.2   41.2   36.2      -    21.4
Fights=2240 finish=100.0% R1 finish=96.0% average=31.5s capped=0
Mirror difficulty vs Normal (both corners)
      Fighter   Easy Normal   Hard Champion
      Topuria   18.8   50.0   70.0     76.2
     McGregor   17.5   38.8   72.5     73.8
      Poirier   22.5   41.2   68.8     65.0
  Volkanovski    0.0   47.5   93.8     86.2
     Holloway    5.0   41.2   82.5     92.5
      Gaethje    8.8   48.8   78.8     85.0
     Oliveira   43.8   47.5   67.5     80.0
    Makhachev   33.8   56.2   66.2     80.0
      Overall   18.8   46.4   75.0   79.8
Hard mirror corner bias (P1 win %, independent seeds swapped between corners)
Topuria=58.8% McGregor=57.5% Poirier=52.5% Volkanovski=57.5% Holloway=56.2% Gaethje=77.5% Oliveira=61.2% Makhachev=53.8% 
P1=59.4%

```

## Full v2.0.2 output

```text
Fixed seeds; dt=1/60; 40 seeds per corner order; draws count as half wins.
Hard vs Hard (row win %, excluding mirrors from overall)
      Fighter      0      1      2      3      4      5      6      7 Overall
      Topuria      -   40.0   52.5   35.0   22.5   51.2   66.2   57.5    46.4
     McGregor   60.0      -   47.5   75.0   65.0   65.0   68.8   53.8    62.1
      Poirier   47.5   52.5      -   67.5   36.2   55.0   57.5   53.8    52.9
  Volkanovski   65.0   25.0   32.5      -   50.0   36.2   51.2   48.8    44.1
     Holloway   77.5   35.0   63.8   50.0      -   55.0   65.0   66.2    58.9
      Gaethje   48.8   35.0   45.0   63.8   45.0      -   53.8   50.0    48.8
     Oliveira   33.8   31.2   42.5   48.8   35.0   46.2      -   57.5    42.1
    Makhachev   42.5   46.2   46.2   51.2   33.8   50.0   42.5      -    44.6
Fights=2240 finish=100.0% R1 finish=54.2% average=61.6s capped=0
Mirror difficulty vs Normal (both corners)
      Fighter   Easy Normal   Hard Champion
      Topuria    1.2   51.2   92.5     98.8
     McGregor   13.8   58.8   70.0     86.2
      Poirier    6.2   48.8   78.8     96.2
  Volkanovski   18.8   45.0   93.8     96.2
     Holloway   17.5   50.0   97.5    100.0
      Gaethje   15.0   46.2   76.2     96.2
     Oliveira   15.0   57.5   83.8     93.8
    Makhachev   17.5   53.8   72.5     87.5
      Overall   13.1   51.4   83.1   94.4
Hard mirror corner bias (P1 win-equivalent %, 95% CI; independent seeds swapped)
Topuria n=80 P1=48.8% CI=[41.3, 56.2]
McGregor n=80 P1=43.1% CI=[34.4, 51.9]
Poirier n=80 P1=50.0% CI=[42.2, 57.8]
Volkanovski n=80 P1=51.2% CI=[45.7, 56.8]
Holloway n=80 P1=48.8% CI=[43.2, 54.3]
Gaethje n=80 P1=54.4% CI=[47.8, 60.9]
Oliveira n=80 P1=47.5% CI=[39.7, 55.3]
Makhachev n=80 P1=51.2% CI=[48.8, 53.7]
Overall P1=49.4% CI=[47.0, 51.8]
Simple human vs Normal, same roster mirrors; 3.33 action opportunities/s, 250ms reaction
Topuria n/corner=200 left=92.0% [87.4, 95.0] right=92.5% [88.0, 95.4] delta=-0.5pp CI=[-3.1, 2.1]
McGregor n/corner=200 left=77.5% [71.2, 82.7] right=77.5% [71.2, 82.7] delta=0.0pp CI=[-3.9, 3.9]
Poirier n/corner=200 left=90.0% [85.1, 93.4] right=93.5% [89.2, 96.2] delta=-3.5pp CI=[-6.4, -0.6]
Volkanovski n/corner=200 left=75.0% [68.6, 80.5] right=75.0% [68.6, 80.5] delta=0.0pp CI=[-2.0, 2.0]
Holloway n/corner=200 left=84.0% [78.3, 88.4] right=85.0% [79.4, 89.3] delta=-1.0pp CI=[-4.4, 2.4]
Gaethje n/corner=200 left=95.5% [91.7, 97.6] right=95.5% [91.7, 97.6] delta=0.0pp CI=[-1.4, 1.4]
Oliveira n/corner=200 left=32.5% [26.4, 39.3] right=37.0% [30.6, 43.9] delta=-4.5pp CI=[-10.8, 1.8]
Makhachev n/corner=200 left=57.5% [50.6, 64.1] right=58.5% [51.6, 65.1] delta=-1.0pp CI=[-4.9, 2.9]
Overall left=75.50% [73.33, 77.54] right=76.81% [74.68, 78.81] delta=-1.31pp CI=[-2.58, -0.05] pairs=1600
AI vs AI at equal difficulty
Easy n=640 attacks/min=16.5 guard=5.2% stamina=93.0 landed/min=10.8 damage/min=107.1 firstKD=23.4s (n=391) duration=48.3s
  methods KO/TKO/SUB/Decision/Draw=599/15/26/0/0 rounds 1/2/3=525/115/0 final-bell=0/640 (0.0% [0.0, 1.2]) capped=0
Normal n=640 attacks/min=19.6 guard=7.1% stamina=91.0 landed/min=9.4 damage/min=104.2 firstKD=25.4s (n=365) duration=49.6s
  methods KO/TKO/SUB/Decision/Draw=593/12/35/0/0 rounds 1/2/3=534/106/0 final-bell=0/640 (0.0% [0.0, 1.2]) capped=0
Hard n=640 attacks/min=21.8 guard=8.9% stamina=89.4 landed/min=6.6 damage/min=90.3 firstKD=30.5s (n=312) duration=60.6s
  methods KO/TKO/SUB/Decision/Draw=590/5/43/0/2 rounds 1/2/3=361/279/0 final-bell=0/640 (0.0% [0.0, 1.2]) capped=0
Champion n=640 attacks/min=24.3 guard=10.6% stamina=87.0 landed/min=5.8 damage/min=92.1 firstKD=30.9s (n=291) duration=59.0s
  methods KO/TKO/SUB/Decision/Draw=615/0/24/0/1 rounds 1/2/3=391/249/0 final-bell=0/640 (0.0% [0.0, 1.2]) capped=0
Defensive survivor vs AI (both corners)
Easy n=640 attacks/min=8.6 guard=45.7% stamina=96.5 landed/min=0.8 damage/min=11.2 firstKD=none (n=0) duration=179.9s
  methods KO/TKO/SUB/Decision/Draw=4/0/0/636/0 rounds 1/2/3=0/0/640 final-bell=636/640 (99.4% [97.8, 99.8]) capped=0
  survivor guard=91.3% stamina=98.6 attacks/min=1.5
Normal n=640 attacks/min=10.2 guard=45.1% stamina=95.8 landed/min=0.8 damage/min=12.4 firstKD=97.5s (n=1) duration=179.9s
  methods KO/TKO/SUB/Decision/Draw=8/0/0/630/2 rounds 1/2/3=0/0/640 final-bell=632/640 (98.8% [96.8, 99.5]) capped=0
  survivor guard=90.0% stamina=98.2 attacks/min=1.8
Hard n=640 attacks/min=11.0 guard=44.5% stamina=95.3 landed/min=0.9 damage/min=13.1 firstKD=none (n=0) duration=179.0s
  methods KO/TKO/SUB/Decision/Draw=58/0/0/580/2 rounds 1/2/3=0/0/640 final-bell=582/640 (90.9% [87.3, 93.6]) capped=0
  survivor guard=89.0% stamina=97.9 attacks/min=2.1
Champion n=640 attacks/min=12.6 guard=43.8% stamina=94.4 landed/min=1.1 damage/min=14.6 firstKD=62.5s (n=3) duration=176.1s
  methods KO/TKO/SUB/Decision/Draw=84/0/0/555/1 rounds 1/2/3=0/4/636 final-bell=556/640 (86.9% [82.7, 90.1]) capped=0
  survivor guard=87.6% stamina=97.3 attacks/min=2.4
```
