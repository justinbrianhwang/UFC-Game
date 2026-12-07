# Fighting simulation research platform

The game will never be commercialized. Its long-term purpose is a fighting-simulation
research platform for adaptive policies, reinforcement learning, reproducible experiments,
and interpretable fighter behavior. `ufc_core` is C++17 and has no raylib dependency.
The game, tournaments, tools, and future agents share the same combat implementation.
The v2.1.0 content update changes behavior and observability, not damage, attack data,
fighter attributes, or special moves.

## Reproducibility

- Use an explicit **nonzero** seed, the same commands, and the same sequence of time
  steps. Match seed zero retains the game's existing random-seed convention.
- Replays are exact within the same executable and floating-point environment. Do not
  assume bitwise equality across standard libraries or architectures: existing AI and
  combat code uses standard-library random distributions and floating-point arithmetic.
  Replacing those distributions would change the established v2.0.2 seed results.
- `FightEnv::reset(seed)` constructs a fresh match. `Match::restart()` resets fighters,
  statistics, habits, and AI state, but continues its RNG stream to produce a new rematch.
  Two matches given identical seeds and identical restart schedules still agree.
- `Match` substeps updates at at most 1/120 s. Use 1/60 s consistently for experiments;
  different command rates/time steps are different experiments, not guaranteed replays.
  Attack/dodge/special commands are edges on the first substep; movement and guard persist.
- `simulateBout` uses external AI controllers at 60 Hz, with side seeds `2*seed+1`
  and `2*seed+2` (unsigned arithmetic; a zero second seed is mapped to 2), and a versus
  Match with the supplied seed. Controllers update only during Fighting, from the same
  pre-command state. Built-in spectator AI updates at the Match substep frequency;
  spectator mode is therefore not a replay of `simulateBout`.
- Tournament seeding uses raw `mt19937` values and explicit Fisher-Yates swaps, so
  bracket generation is independent of `shuffle`/distribution implementations.
- Achievement dates intentionally use the local calendar and are outside simulation state.

## Observations, commands, events

`FighterObservation` includes position/facing, HP, stamina, head/body/leg damage,
fighter state, attack phase/type/progress, special cooldown, and knockdowns suffered.
`Observation` includes both fighters, distance, round number/limit, remaining round
time, round phase, terminal flag, winner, finish method, and total fighting seconds.
`attack` is meaningful only when `phase != AttackPhase::None`.

`FighterCommand` contains movement direction, fast step, guard, slip, duck, attack
edge/type, and special edge. These are the same actions used by the front end.
An agent can inspect `FightEnv::match()` for statistics and habit models as well.
The core exposes the full state; an experiment may mask opponent information to
create a partially observed task.

`FightEnv` forces versus on, training off, and spectate off. Each `step(a,b,dt)`
returns the observation **after** applying commands and all queued events. The
first step includes the initial `RoundStart`; subsequent steps drain each event
exactly once. `done` means a real terminal fight result, not a caller-imposed cap.
After termination, steps leave the observation frozen. Invalid/nonpositive dt
does not advance Match, though queued events are still drained.

```cpp
#include "FightEnv.h"

int main() {
    MatchConfig config;
    config.seed = 2100;
    config.rounds = 3;
    FightEnv env(0, 1, config);
    Observation observation = env.reset(2100);
    AIController opponent(env.match().fighter(1).profile().style,
                          Difficulty::Hard, 4202);
    opponent.setAdaptive(true);
    for (int frame = 0; frame < 900 * 60 && !observation.over; ++frame) {
        FighterCommand action, response;
        if (observation.roundPhase == RoundManager::Phase::Fighting) {
            const auto& self = observation.fighters[0];
            action.moveDir = observation.distance > 140
                ? (self.x < observation.fighters[1].x ? 1.0f : -1.0f) : 0;
            action.hasAttack = frame % 18 == 0;
            action.attack = AttackType::Jab;
            response = opponent.update(env.match().fighter(1),
                                       env.match().fighter(0), 1.0f / 60);
        }
        StepResult result = env.step(action, response);
        observation = result.observation;
        // Consume result.events, compute reward, and record the transition here.
    }
}
```

To reset an experiment, reset its external controllers, action cadence, and recurrent
agent state too; resetting the environment cannot reset objects it does not own.

`simulateBout(a,b,difficultyA,difficultyB,seed,adaptive,rounds,cap)` returns winner
side, method, current/end round, fighting seconds, both final statistics, and `capped`.
The single adaptive argument applies to **both** controllers. For mixed policies,
use FightEnv or a versus Match with separate controllers. The cap is simulation time
including intros/breaks, rounded down to whole 60 Hz steps. Capped results have
winner -1 and method None; distinguish them from terminal draws. Negative or
nonfinite caps throw `std::invalid_argument`.

## CSV trace and tools

Build without graphics:

```text
cmake -S . -B build-core -DUFC_BUILD_GAME=OFF
cmake --build build-core --config Release
build-core/Release/logic_tests.exe
build-core/Release/balance_sim.exe --quick
build-core/Release/fight_env_demo.exe trace.csv
```

On single-configuration platforms the executables live directly in `build-core`.
The demo uses roster 0 versus roster 1, Match seed 2100, a scripted jab agent,
and adaptive Hard AI seed 4202. It writes one row per 1/60 s step, including
intro/break and the terminal step, with classic-locale numbers and float round-trip precision.

Column order (53 columns):

1. `time`: simulation time including intros and breaks, after the step.
2. `f0_` then `f1_` fields: `x, facing, health, stamina, head_damage, body_damage,
   leg_damage, state, phase, attack, phase_progress, special_cooldown, knockdowns`.
3. `distance, round, max_rounds, round_time_left, round_phase, over, winner, method,
   fight_seconds`.
4. `a0_` then `a1_` fields: `move, fast_step, guard, slip, duck, has_attack, attack, special`.
5. `events`: a quoted CSV field, empty when no events occurred.

Enums use their integer values in the contract headers; booleans are 0/1.
Each event is `type|fighter|x|y|magnitude|attack|heavy|text`; events are separated by
semicolons. Within text, backslash escapes backslash, pipe, semicolon, newline (`\n`),
and carriage return (`\r`). CSV quotes are doubled. Parse CSV first, then split
events/fields on unescaped separators. Commands are those submitted for that row's
transition, and observations are its resulting state.

`balance_sim` retains the existing corner, difficulty, duration, and human/survivor
experiments. Forward-order AI fights without telemetry use `simulateBout`; swapped
controller streams and frame telemetry retain the explicit loop. The new section
reports adaptive Hard versus fixed Hard, both versus jab-masher/turtle/high-kicker,
and changes in equal-Hard roster win rates. The habit probes share the previous
human bot's 18-frame input cadence; the checked-in v2.0.2 tool contained the mixed
SIMPLE human and survivor bots, so the three named habit probes were added explicitly.
Full and quick sample counts and measured results are in [BALANCE.md](BALANCE.md).

## Adaptive model

Models observe both fighters in every mode during fighting. Guard/distance/movement
use integrated time weights; started attacks and dodge starts use event weights.
All decay with a 20-second half-life. Special chains count as one attack; buffered
basic attacks count individually. Retreat counts voluntary walking/guard movement
away from the opponent, excluding hit stun and knockback.

Reads begin after six fighting seconds. Attack-based reads additionally need four
observed starts and fade confidence when their remaining attack weight falls below
four. Passive reads need no attacks, so a pure turtle is readable.

| Read | Threshold | Full strength | Behavior modifier |
| --- | --- | --- | --- |
| CounterMashing | repeat share > .45; at least 15 attacks/min | .85 | Anticipate repeated strikes late in recovery; more slip/counters |
| PunishGuard | guard time > .35 | .80 | More takedowns/clinch/body shots; closer preferred range |
| RangeVsKicks | high-kick share > .25 | .65 | More range, guard through slow wind-ups, close jab intercepts, low kicks |
| PressureRetreat | retreat share > .55; recent movement weight > 1 s | .95 | Closer preferred range, earlier fast-step pressure |
| BaitDodges | dodges/min > 12 | 30 | More feints, delayed follow-up |
| StuffTakedowns | grapple share > .30 | .70 | More space, defense on shots, recovery uppercuts |

Strength rises linearly, is clamped to 0..1, then is scaled by difficulty:
Easy .25, Normal .55, Hard .80, Champion 1.00. `activeReads()` filters scaled
strengths below .15. Reads are strongest first with stable tie order. The style's
AIStrategy still determines ordinary attacks, tempo, specials, and base range;
adaptation modifies these choices and adds situational responses.

## Front-end integration and persistent records

- Mode priority is training, then spectate, then versus. Training has a stationary
  side-1 controller; spectate has both controllers and ignores both input commands.
  `ai(side)` returns null for human or invalid sides. `adaptiveAI` reaches every AI.
- Call `cornerAdvice` during the break before the next round starts: per-round
  counters reset when positions reset at BreakOver. Advice is deterministic, has
  no duplicate lines, is limited by maxLines, and keeps each line at most 60 characters.
- `CounterHit` increments the attacker's counter count. `PerfectDodge` increments
  the **defender's** perfect-dodge count. Existing event semantics are preserved:
  `event.fighter` for PerfectDodge still identifies the **attacker**, so use
  `1 - event.fighter` when crediting a dodge from an event.
- Damage taken is actual HP loss during contact resolution, including chip and
  excluding overkill, between-round healing, or training-dummy restoration. Existing
  dealt-damage/event magnitudes keep their original calculated-damage semantics.
  Direct test/tool calls to `Fighter::takeDamage` outside Match are not Match events.
- `specialMoves` remains specials **started**, not specials landed. Specialist uses
  that existing statistic, as specified. Counter/dodge/damage totals survive round
  resets and clear on full reset/restart.
- Record the fight/versus match/title/tournament win once, then call
  `evaluateAchievements(context)`. It returns only newly unlocked IDs and is
  idempotent. It does not record fights or increment tournament wins itself.
  Pass `own` or `report.stats` for per-fight achievements; a missing statistic
  cannot qualify as a flawless fight. Set `spectated` only after watching a bout
  to completion. Set championshipWon/tournamentWon only for the human's win.
- Profile additions: `achievement.<id>=YYYY-MM-DD`, `tournament=<single line>`,
  `tournament_wins=<count>`, `bind.<action>=<int>`, `knockout_wins=<count>`, and
  `adaptive_ai=0/1` (the front-end preference, default true for older profiles).
  Binding names allow ASCII letters, digits, underscore, dot and hyphen (1..80 chars).
  Key codes remain opaque signed integers to the core. Unknown achievement IDs
  survive load/save; unknown ordinary keys retain the existing ignored behavior.
- A private lifetime knockout counter distinguishes KO/TKO from submission finishes.
  Legacy files still load; their missing knockout counter starts at zero because
  the truncated history cannot reconstruct lifetime KO/TKO wins reliably.
- `resetRecords()` clears achievements, tournament state/wins, and knockout wins,
  while preserving control/music/adaptive settings and key bindings.
- Tournament `record()` requires the current bout, a valid entrant winner, a
  decisive method, and round 1..5. Draw/None cannot advance a bracket; replay a
  drawn/capped bout or explicitly apply a caller-defined decisive tiebreak. Serialized brackets regenerate entrants from the seed and
  replay validated results in order; malformed data leaves the tournament inactive.

## Achievement catalog

Per-fight stat achievements can use a human's versus stats if the caller supplies
them; watched AI statistics never qualify. Win conditions below mean a human win
against the computer. Persistent totals are updated by record methods before evaluation.

| Stable ID | Title | Condition |
| --- | --- | --- |
| first_win | FIRST BLOOD | First win against the computer |
| ko_artist | KO ARTIST | 10 lifetime KO/TKO wins; submissions excluded |
| flawless | FLAWLESS | Win with strictly less than 10 HP damage taken |
| comeback | COMEBACK | Win after suffering at least one knockdown |
| combo_master | COMBO MASTER | Longest combo at least 5 in one fight |
| untouchable | UNTOUCHABLE | At least 3 perfect dodges in one fight |
| counter_puncher | COUNTER PUNCHER | At least 5 counter hits in one fight |
| go_the_distance | GO THE DISTANCE | Win by decision |
| five_round_war | FIVE ROUND WAR | Win a title fight by decision in round 5 |
| champion | CHAMPION | Championship won, or a recorded title |
| tournament_winner | TOURNAMENT WINNER | Tournament won, or a recorded tournament win |
| globetrotter | GLOBETROTTER | At least one recorded win with every roster fighter |
| legend | LEGEND | Any fighter reaches mastery level 10 |
| giant_killer | GIANT KILLER | Win against Champion difficulty |
| outsmart | OUTSMART | Win against adaptive Hard or Champion AI |
| rival_night | RIVAL NIGHT | 10 recorded local versus matches |
| sharpshooter | SHARPSHOOTER | At least 70% accuracy over at least 20 attempts |
| leg_kicker | LEG KICKER | At least 15 leg strikes landed in one fight |
| specialist | SPECIALIST | Win with specialMoves >= 3 (specials started) |
| spectator | SPECTATOR | Watch a bout to completion |

## Python SDK and automated evaluation

The v2.2.0 `ufc_env` package implements synchronous two-agent sessions, Gymnasium
and PettingZoo adapters, resettable agents, evaluation reports and verified replay
traces. See [SDK.md](SDK.md) for installation, the exact observation/action schemas,
seed mapping, reward semantics, measured training results, and reproducibility limits.
Python is optional (`UFC_BUILD_PYTHON=OFF` by default). SDK matches have zero mastery
bonuses and never read or write the player's profile.

## SDK information access (v2.2.0)

The SDK's native AI is a **privileged reference policy**. AIController reads the
opponent's current AttackData range, startup time, target and grapple flag. These
can describe individual special-chain steps and are not in FighterObservation.
The adaptive OpponentModel also reads isPerformingSpecial() and exact
timeSinceDodgeStart(), neither of which is in the observation contract. Ordinary
position, state, phase, progress, stamina and guarding reads overlap the public
observation. The controller reads its own special definition and canAct state.
It does not read the opponent's unsubmitted command or the combat RNG. Python
user policies receive copied observations, with no mutable Fighter/Match access.
The public observation omits hidden timers, buffers, combo state and habit models;
it is not asserted to be Markov.

In-game Exhibition calls AI inside Match::update at each 1/120-second substep.
simulateBout and the SDK call controllers once per 1/60-second control step, only
while Fighting. These control frequencies are different benchmark conditions.

Trace schema 1 follows include/ReplayTrace.h. Numbers use the classic C locale;
command floats have nine significant digits. Hashes are FNV-1a over individual
observation fields (no struct padding), using the same build's scalar byte
representations. END and both counts are mandatory. Paths are UTF-8. Recording
starts a fresh match with the current nonzero native seed. Its first step sets
the fixed control dt; changing dt during recording is rejected before stepping.
reset clears a recording and refreshes its header. Legacy seed zero remains
random; SDK explicit seeds use SplitMix64 (increment then finalizer), low 32 bits,
with zero replaced by 0x6d2b79f5. No combat RNG algorithm is replaced.

## Live control, parallel runs and local tooling (v2.3.0)

- **Live control:** `src/LiveServer.cpp` hosts sessions of the same `FightEnv` behind a local protocol
  ([PROTOCOL.md](PROTOCOL.md)); the game's `--live` mode is that server plus a renderer of the session's
  authoritative state ([LIVE_SIMULATION.md](LIVE_SIMULATION.md)). Simultaneous action semantics are the
  same as in `MatchSession`: both sides' commands for step t come from the same pre-action state and are
  applied together in one `FightEnv::step`. Server-side `native:*` controllers are the privileged
  reference AI; external clients see only the public observation.
- **Parallel evaluation and vectorized training:** [PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md). The
  canonical schedule (ids, pairs, gameplay ids, seeds) is independent of the worker count.
- **Model registry** ([MODEL_REGISTRY.md](MODEL_REGISTRY.md)) and **dashboard**
  ([EXPERIMENT_DASHBOARD.md](EXPERIMENT_DASHBOARD.md)): local JSON and self-contained HTML.
- **Research runs never touch player data:** the SDK, the live server and `ufc-eval` do not read or
  write the game profile or career records; the game in `--live` or `--replay` mode does not record
  fights in the profile.
- **Reproducibility scope:** results are identical within a build for the same seeds and actions, across
  worker counts and between the in-process and live interfaces (tested). Across operating systems and
  compilers, traces recorded with MSVC replayed with every state hash matching under GCC for the builds in
  [SDK_VERIFICATION.md](SDK_VERIFICATION.md); this is observed, not guaranteed for other compilers, CPUs or
  GPUs.

## Advanced combat and the AI research toolkit (v2.4.0)

- **Authoritative path.** One C++ `Match` per bout owns both fighters and the shared grappling state
  (`AdvancedState`: position, clinch control, ground position and top side, timed attempts, submission).
  `src/MatchAdvanced.cpp` applies the advanced rules only when the match's ruleset is `advanced-1`; the
  Legacy path, its random stream and its hashes are untouched. `FightEnv` wraps `Match` for every interface:
  pybind11 (`MatchSession`, Gymnasium, PettingZoo, `ufc-eval`, `ufc-zoo`, `ufc-selfplay`, `ufc-league`,
  `ufc-bench`), the local server (`src/LiveServer.cpp`, also hosted inside the game by `--live`) and the
  game's replays; the game's own fights drive the same `Match` class directly. Rendering (raylib in the game, the CPU rasterizer in the SDK) reads state
  snapshots and never writes to the match. Rewards are computed in Python from the core's statistics and
  observations by one reward implementation ([REWARD_DESIGN.md](REWARD_DESIGN.md)).
- **Rules and contracts:** [ADVANCED_COMBAT.md](ADVANCED_COMBAT.md),
  [COMBAT_STATE_MACHINE.md](COMBAT_STATE_MACHINE.md), [OBSERVATION_SCHEMA_V2.md](OBSERVATION_SCHEMA_V2.md),
  [ACTION_SCHEMA_V2.md](ACTION_SCHEMA_V2.md), machine-readable specs in `docs/spec/`,
  [COMPATIBILITY.md](COMPATIBILITY.md).
- **Observations:** state, RGB, synchronized multimodal and semantic text, with versioned perturbations
  ([VISUAL_OBSERVATIONS.md](VISUAL_OBSERVATIONS.md), [MULTIMODAL_AGENTS.md](MULTIMODAL_AGENTS.md),
  [ROBUSTNESS.md](ROBUSTNESS.md)).
- **Learning:** model zoo ([MODEL_ZOO.md](MODEL_ZOO.md)), self-play with frozen snapshots
  ([SELF_PLAY.md](SELF_PLAY.md)), round-robin and knockout leagues with Elo ([AI_LEAGUE.md](AI_LEAGUE.md)).
- **Evaluation:** benchmark protocol with clean, robustness, generalization and adaptation conditions and
  shared `metrics_v2` ([BENCHMARK_PROTOCOL.md](BENCHMARK_PROTOCOL.md), [METRICS.md](METRICS.md),
  [GENERALIZATION.md](GENERALIZATION.md)).
- **Reproducibility:** what is exact and what is statistical, seeds and streams, result identities:
  [REPRODUCIBILITY.md](REPRODUCIBILITY.md).
- **Scope of claims.** Everything shipped with 2.4.0 was trained with small budgets on a laptop CPU to show
  that each workflow is real end to end; none of the checkpoints is a competitive fighter, and no ranking
  of algorithms follows from them.
