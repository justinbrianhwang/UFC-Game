# v2.0.1 core stabilization and balance

Measured with the MSVC 2022 Release core build, without raylib. The baseline is
the v2.0.0 combat and AI implementation, measured with the new simulator before
combat or AI tuning. The final measurement uses the same seeds and schedule.

## Reproduce

Run from the repository root in PowerShell:

```powershell
$cmake = 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
& $cmake -S . -B build-core -G 'Visual Studio 17 2022' -A x64 -DUFC_BUILD_GAME=OFF
& $cmake --build build-core --config Release
build-core/Release/logic_tests.exe
build-core/Release/balance_sim.exe
# Short smoke run, not sufficient for balance conclusions:
build-core/Release/balance_sim.exe --quick
```

The full run includes 5,440 fights: 2,240 roster matchups, 2,560 difficulty
mirrors, and 640 Hard corner mirrors. Each matchup has 40 seeds in each corner
order (80 fights). Quick mode uses four seeds per corner order (544 fights).
Both controllers observe the same pre-update Match state and submit explicit
commands in versus mode at 1/60 second. Controllers advance only during fighting,
not during intros or breaks. There are three 60-second rounds. The cap is 240
seconds of total simulated time, including intros and breaks; capped fights are
reported as errors and never counted as draws. No fight hit the cap.

Displayed percentages count draws as half wins. Overall fighter rates exclude
mirrors. Average length counts fighting time only. R1 finish is a percentage of
all roster matchups, not just finishes. A finish means KO, TKO, or submission.
Seeds are fixed in the executable, including independent controller seeds that
swap with the fighters. The corner test measures the actual P1 result and does
not manufacture a 50% result by complementing a single simulation.

## Before and after

| Fighter | Baseline overall | Final overall |
| --- | ---: | ---: |
| Topuria | 68.4% | 45.4% |
| McGregor | 43.6% | 59.1% |
| Poirier | 49.6% | 54.1% |
| Volkanovski | 53.0% | 47.0% |
| Holloway | 87.3% | 54.5% |
| Gaethje | 34.8% | 49.3% |
| Oliveira | 41.8% | 46.4% |
| Makhachev | 21.4% | 44.3% |

| Metric | Baseline | Final |
| --- | ---: | ---: |
| Easy vs Normal | 18.8% | 12.5% |
| Normal vs Normal | 46.4% | 49.8% |
| Hard vs Normal | 75.0% | 82.2% |
| Champion vs Normal | 79.8% | 94.4% |
| Hard mirror P1 rate | 59.4% | 52.0% |
| Finish rate | 100.0% | 100.0% |
| Round-one finish rate | 96.0% | 56.2% |
| Average fighting time | 31.5 s | 61.0 s |

Every final overall fighter rate is inside 40-60%. The final difficulty ladder
is strictly increasing for each of the eight fighters, not only in aggregate.
Final mirror P1 rates range from 46.2% to 56.2%. These are finite-sample estimates,
not guarantees for every seed or individual matchup. The 40-60% target applies
to overall roster performance; individual matchups still have strong advantages.
All roster fights still finish, but 43.8% now survive round one. No decision-rate
target was imposed; human play may produce a different distribution.

## Changes and verification

- SIMPLE advances its neutral chain only when the matching AttackStarted event
  arrives within the pending window. Ignored presses and replacement buffers no
  longer skip punches. Timers, mismatched starts, and directional resets follow
  the new public header contract.
- Save flushes and closes the temporary file, copies the previous main file to
  `.bak`, then replaces the main file. Copy failure aborts replacement. Load uses
  a fresh candidate for each attempt, falls back to the backup, and preserves the
  existing profile and backup flag if neither file works.
- Championship generation searches ordered triples and prioritizes different
  neighboring style families, grappling representation, then minimum rating
  inversions. Seeded tie selection uses raw mt19937 output. Loading accepts the
  rating inversions that style variety can require, including older valid runs.
- Scripted play exposed P1 priority on simultaneous active strikes: P1's hit stun
  used to cancel P2's already active strike before its resolution. Active strikes
  can now trade on the contact substep; hit stun clears the pending attack before
  the next update. Startup strikes still interrupt normally. Terminal knockouts
  and knockdowns still stop the victim's attack.
- AI defenses now react within the short basic startup windows and favor guarding
  head strikes, while retaining slips and grapple defense. Reactive defense no
  longer chooses a late Cross that cannot beat the incoming strike. Longer attack
  decision intervals reduce round-one finishes. Short-range choices outside reach
  now close the gap and retry instead of wasting the entire decision interval.
- Style changes: CounterStriker closes to 130 pixels; Grappler and Wrestler use
  clinches against guard and mix strikes with their signature grappling specials;
  Wrestler closes to 95 pixels. PowerStriker includes setup punches. VolumeStriker
  sometimes targets body or legs. Style tempo multipliers are Pressure 1.15,
  Counter 0.78, Pocket 1.00, AllRounder 1.05, Volume 1.05, Power 0.85, Grappler 1.15,
  and Wrestler 1.12.

No fighter stats, roster ratings, special move numbers, basic attack data, or
damage formulas changed. Difficulty changes behavior only. The final parameter
tuples (reaction seconds, defend probability, aggression, smart choice, counter
probability) are Easy (0.12, 0.45, 0.85, 0.30, 0.05), Normal
(0.08, 0.60, 1.00, 0.60, 0.20), Hard (0.05, 0.85, 1.10, 0.80, 0.35), and Champion
(0.025, 0.98, 1.25, 0.90, 0.65).

The Release logic suite passes 180,502 checks. New 60 fps scripts use two
SimpleControls instances and feed every AttackStarted event back to its side:
2-frame mashing for two seconds, 0.25/0.5/1-second presses, stun/exhaustion,
One-Two/One-Two-Hook recognition, slip timing, guard chip at 25%, startup counters,
leg movement penalties, body stamina drain, and simultaneous strike trades.
Both facing directions are tested with swapped round positions: the existing
push-box rule intentionally prevents walking through an opponent. The requested
dodge, guard, startup-counter, and body-part scenarios revealed no additional bug.

Persistence tests include a non-ASCII temporary directory using Unicode escapes,
exact backup content, corrupt/empty/missing main files, failed backup creation,
both files failing, and unchanged state on load failure. Championship tests cover
all players, 50 seeds, all four difficulties, optimal rating inversion counts,
determinism, distinct opponents, champion selection, and serialization.

MSVC /W3 Release builds without warnings. GCC was not available in this environment
and WSL enumeration was denied, so a GCC -Wall build is not claimed. All new core
code uses portable C++17 and has no raylib dependency.

## Front-end integration

Feed `event.attack` into that side's `SimpleControls::onAttackStarted()` for every
AttackStarted event, including special steps. Keep one controller per side and
reset both on match/restart transitions. `loadedFromBackup()` is available after
a successful load. No README roster-stat update is needed. Existing header and
front-end edits belong to the parallel front-end work and were not overwritten.

## Full baseline output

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

## Full final output

```text
Fixed seeds; dt=1/60; 40 seeds per corner order; draws count as half wins.
Hard vs Hard (row win %, excluding mirrors from overall)
      Fighter      0      1      2      3      4      5      6      7 Overall
      Topuria      -   35.0   43.8   32.5   27.5   50.0   71.2   57.5    45.4
     McGregor   65.0      -   45.0   71.2   53.8   61.2   57.5   60.0    59.1
      Poirier   56.2   55.0      -   65.0   42.5   56.2   55.0   48.8    54.1
  Volkanovski   67.5   28.8   35.0      -   62.5   40.0   45.0   50.0    47.0
     Holloway   72.5   46.2   57.5   37.5      -   43.8   57.5   66.2    54.5
      Gaethje   50.0   38.8   43.8   60.0   56.2      -   47.5   48.8    49.3
     Oliveira   28.8   42.5   45.0   55.0   42.5   52.5      -   58.8    46.4
    Makhachev   42.5   40.0   51.2   50.0   33.8   51.2   41.2      -    44.3
Fights=2240 finish=100.0% R1 finish=56.2% average=61.0s capped=0
Mirror difficulty vs Normal (both corners)
      Fighter   Easy Normal   Hard Champion
      Topuria    2.5   43.8   93.8     98.8
     McGregor   18.8   52.5   80.0     86.2
      Poirier    2.5   51.2   75.0     92.5
  Volkanovski   15.0   38.8   91.2     97.5
     Holloway   13.8   47.5   95.0    100.0
      Gaethje   18.8   48.8   81.2     96.2
     Oliveira   16.2   58.8   76.2     95.0
    Makhachev   12.5   57.5   65.0     88.8
      Overall   12.5   49.8   82.2   94.4
Hard mirror corner bias (P1 win %, independent seeds swapped between corners)
Topuria=55.0% McGregor=53.8% Poirier=50.0% Volkanovski=53.8% Holloway=46.2% Gaethje=52.5% Oliveira=48.8% Makhachev=56.2% 
P1=52.0%

```
