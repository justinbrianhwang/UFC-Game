<div align="center">

<img src="assets/figure/logo.png" width="140" alt="Logo">

# UFC: Octagon Championship

**A 2D real-time MMA fighting game and fighting-simulation research platform, written in modern C++17 with raylib**

**Unofficial · Non-Commercial · Research Project**

*For research and education only. Not affiliated with, sponsored or endorsed by the UFC, Zuffa, LLC, TKO Group Holdings or any athlete. The Apache-2.0 license covers only the original source code — see [Purpose, license and third-party rights](#purpose-license-and-third-party-rights).*

Eight fighters with their own styles and signature moves · real-time striking with stamina, guard, dodges and counters · combinations · body-part damage · style-based AI with four difficulty levels · **championship mode** · **local 2-player versus** · **career records and fighter mastery** · beginner-friendly **4-button controls** and gamepad support · *new in 2.4.0:* optional **advanced MMA rules** (stance, clinch, takedowns, five ground positions, submissions) and an **AI research toolkit** (model zoo, self-play, league, benchmarks)

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![raylib](https://img.shields.io/badge/raylib-5.5-black)
![CMake](https://img.shields.io/badge/CMake-3.20%2B-064F8C?logo=cmake&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-10%2F11-0078D6?logo=windows&logoColor=white)
![Ubuntu](https://img.shields.io/badge/Ubuntu-22.04%2B-E95420?logo=ubuntu&logoColor=white)
![License](https://img.shields.io/badge/license-Apache--2.0-D20A0A)
![Unofficial](https://img.shields.io/badge/unofficial-non--commercial%20research-555555)

<a href="https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.3.0"><img src="https://img.shields.io/badge/Download-v2.3.0-D20A0A?style=for-the-badge&logo=github&logoColor=white" alt="Download v2.3.0"></a>

**Recommended:** download the ready-to-play build from the **[Releases page](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.3.0)** — `.zip` for Windows, `.tar.gz` (with a one-step `run.sh`) for Ubuntu.

*Version 2.4.0 (this source tree) is a local release candidate and has not been published yet; the latest published release is v2.3.0. Build 2.4.0 from source as shown in [Build](#build).*

<img src="assets/figure/screenshots/battle.png" width="100%" alt="In-fight screenshot">

</div>

---

## Highlights

| | |
|---|---|
| **Fight system** | Jab, cross, hook, uppercut, body punch, low / middle / high kick, takedown, clinch knee and a unique special per fighter. Every technique has startup → active → recovery phases with hitbox / hurtbox collision and hits only once. |
| **Defense** | Guard (25 % damage), slip and duck (avoid head strikes), last-moment **PERFECT DODGE**, **COUNTER HIT** ×1.3 when you catch a wind-up. |
| **Stamina & damage** | HP and stamina 0–100. Stamina bands scale your damage and speed; at 0 you cannot strike. Head / body / leg damage is tracked separately — head shots cause knockdowns, body shots drain stamina, leg kicks slow footwork. |
| **Combinations** | Input buffer on a `std::deque` recognises One-Two, One-Two-Hook, Boxing Combination, Cross-Hook-Cross, One-Two-Low Kick, Slip Counter and Body-Uppercut. |
| **AI** | Strategy pattern: one strategy per fighting style (pressure, counter-striking, volume, wrestling...). Difficulty changes reaction time, defense rate, aggression and decision quality — never raw damage. |
| **Rules** | 3 × 60 s rounds (shown as a 5:00 broadcast clock), 5 s breaks, KO / TKO / Submission / Decision / Draw, 10-point-must scoring. |
| **Game modes** | **Fight Now** (vs the computer), **Championship** (four bouts up the rankings, ending in a five-round title fight against the champion; the run is saved), **Versus** (two players on one keyboard or two gamepads), **Training** (stationary opponent). |
| **Controls** | **Simple** scheme by default: Punch / Kick / Grab / Special + a direction (mash Punch for Jab → Cross → Hook). The original one-key-per-technique **Pro** scheme is one switch away in Settings. Xbox-style gamepads work everywhere. |
| **Progression** | Every fight against the computer is saved: career record, finishes, titles, a 12-fight history and per-fighter **mastery levels** (Rookie → Legend). Each level gives +1 % stamina recovery against the computer. |
| **Adaptive AI** | The computer models your habits while you fight (`OpponentModel`) and adapts on top of its style strategy: mash punches and it counters more, turtle up and it shoots takedowns, spam high kicks and it keeps range. The HUD shows what it has read (*"CPU READS: YOU MASH PUNCHES - MORE COUNTERS"*). Behaviour only — never extra damage. |
| **Tournament & exhibition** | Eight-man single-elimination **tournament** (enter with a fighter or spectate; watch or simulate the other bouts) and **exhibition** AI-vs-AI fights with 1× / 2× / 4× speed. |
| **Corner & achievements** | Between rounds your corner gives advice based on the round's numbers and the opponent's habits. 20 achievements, rebindable keys for solo / player 1 / player 2. |
| **Python Agent SDK** | `pip install` the `ufc_env` package (C++ core via pybind11) and drive either fighter from Python: Gymnasium and PettingZoo environments, a small agent plug-in interface, reproducible batch evaluation (`ufc-eval`, also on several CPU cores), PPO training examples, and verified replays you can watch in the game. See [Research use](#research-use). |
| **Live agent control** | Start a local simulation server (`ufc-server`, or the game itself with `--live`) and control either or both fighters from your own Python model while you watch the match in the game window. Local only: no account, hosted service or paid resource. |
| **Advanced rules** *(2.4.0, optional)* | *Settings → Rules → Advanced*: orthodox / southpaw stance and stance switching, feints, clinch control, takedowns and sprawls, five ground positions (full guard, half guard, side control, mount, back control) with sweeps, escapes and stand-ups, ground strikes, choke and armbar with escapes, cage pressure. The same four buttons do it all: the HUD shows what each button does in the current position. The classic rules stay the default and are unchanged. |
| **Fight-night extras** *(2.4.0)* | Event-driven commentary (off / normal / frequent), a slow-motion **finishing replay** that is shown only if a re-simulation of the recorded fight reproduces it exactly (any key skips; it never changes the result or your records), a **tactical analysis** page after each fight (TAB), and **custom fictional fighters** loaded from JSON files ([docs/CUSTOM_FIGHTERS.md](docs/CUSTOM_FIGHTERS.md)). |
| **Presentation** | Broadcast-style HUD, painted fighter sprites, fight-night arena, hit sparks, screen shake, KO slow motion, dynamic camera zoom, crowd ambience and an original soundtrack. |

## Screenshots

| Main menu | Championship: road to the title |
|---|---|
| ![Main menu](assets/figure/screenshots/main_menu.png) | ![Championship](assets/figure/screenshots/championship.png) |
| **Adaptive AI reading the player** | **Tournament bracket** |
| ![Adaptive AI](assets/figure/screenshots/adaptive_ai.png) | ![Tournament](assets/figure/screenshots/tournament.png) |
| **Achievements** | **Exhibition (AI vs AI)** |
| ![Achievements](assets/figure/screenshots/achievements.png) | ![Exhibition](assets/figure/screenshots/exhibition.png) |
| **Local versus (2 players)** | **Records & fighter mastery** |
| ![Versus](assets/figure/screenshots/versus.png) | ![Records](assets/figure/screenshots/records.png) |
| **Corner advice between rounds** | **Tournament: watch, fight or simulate** |
| ![Corner advice](assets/figure/screenshots/corner_advice.png) | ![Tournament progress](assets/figure/screenshots/tournament_progress.png) |
| **Fighter select** | **Result, statistics & mastery XP** |
| ![Fighter select](assets/figure/screenshots/fighter_select.png) | ![Result](assets/figure/screenshots/result.png) |

<p align="center"><img src="assets/figure/screenshots/battle_2.png" width="100%" alt="Knockdown"></p>

**Advanced rules (2.4.0)**

| Ground fight: mount | Side control and an armbar attempt |
|---|---|
| ![Advanced rules: mount](assets/figure/screenshots/advanced_ground.png) | ![Advanced rules: armbar attempt](assets/figure/screenshots/advanced_submission.png) |
| **Verified finishing replay** | **Tactical analysis** |
| ![Finishing replay](assets/figure/screenshots/finish_replay.png) | ![Tactical analysis](assets/figure/screenshots/tactical_analysis.png) |
| **Custom fictional fighters** | **Local versus under advanced rules** |
| ![Custom fighters](assets/figure/screenshots/custom_fighters.png) | ![Versus, advanced rules](assets/figure/screenshots/advanced_versus.png) |

## Roster

| Fighter | Style | Power | Speed | Stamina | Defense | Grappling | Signature move |
|---|---|---|---|---|---|---|---|
| Topuria | Pressure Boxer | 98 | 92 | 88 | 93 | 85 | El Matador Combination |
| McGregor | Counter Striker | 97 | 95 | 72 | 82 | 65 | Notorious Left Hand |
| Poirier | Pocket Boxer | 94 | 85 | 92 | 90 | 78 | Diamond Combination |
| Volkanovski | All-Rounder | 85 | 94 | 97 | 95 | 90 | Great Counter |
| Holloway | Volume Striker | 83 | 94 | 100 | 88 | 75 | Blessed Rush |
| Gaethje | Power Striker | 97 | 85 | 85 | 82 | 80 | Highlight Overhand |
| Oliveira | Grappler | 88 | 88 | 90 | 82 | 99 | Submission Attempt |
| Makhachev | Wrestler | 88 | 86 | 95 | 95 | 100 | Takedown Control |

Ratings are game-balance values, not official statistics.

## Controls

**Simple** (default) — four buttons, the direction you hold changes the technique. *Forward* means toward your opponent.

| Key | Action | Direction + button | Technique |
|---|---|---|---|
| `J` | Punch | `J` (repeat) | Jab → Cross → Hook |
| `K` | Kick | forward / back + `J` | Cross / Hook |
| `L` | Grab | `W` + `J` / `S` + `J` | Uppercut / Body punch |
| `O` | Signature special | `K` / `W` + `K` / `S` + `K` | Middle / High / Low kick |
| `Space` | Guard (hold) | `L` / back + `L` | Takedown / Clinch knee |
| `A` / `D` | Move | `W` / `S` (tap) | Slip / Duck |
| `Shift` | Dash | `Esc` · `F11` · `F2` | Pause · Fullscreen · Mute |

**Versus** (local 2 players, always Simple)

| | Move / Slip / Duck | Punch | Kick | Grab | Special | Guard | Dash |
|---|---|---|---|---|---|---|---|
| **Player 1** | `W A S D` | `F` | `G` | `H` | `T` | `Space` | `Left Shift` |
| **Player 2** | arrows | `,` / `Num1` | `.` / `Num2` | `/` / `Num3` | `;` / `Num4` | `Right Shift` / `Num0` | `Right Ctrl` / `Num Enter` |
| **Gamepad** | stick / d-pad | `X` | `A` | `B` | `Y` | `RB` / `RT` | `LB` |

Gamepad 1 controls player 1 (and the single-player fighter), gamepad 2 controls player 2. `Start` pauses.
All SIMPLE keys can be rebound for solo, player 1 and player 2 in *Settings → Key bindings*. In exhibition fights `Tab` changes the speed (1× / 2× / 4×).

<details>
<summary><b>Pro controls</b> (one key per technique, Settings → Controls → PRO)</summary>

| Key | Action | Key | Action |
|---|---|---|---|
| `A` / `D` | Move | `W` / `S` | Slip / Duck |
| `Shift` | Fast step | `Space` | Guard (hold) |
| `J` / `K` / `L` | Jab / Cross / Hook | `U` / `H` | Uppercut / Body punch |
| `N` / `B` / `M` | Low / Middle / High kick | `O` | Signature special |
| `T` / `G` | Takedown / Clinch knee | `Esc` | Pause |

</details>

## Architecture

The code is split into a **game-logic core** (`ufc_core`, no raylib dependency, covered by headless tests) and a **presentation layer** built on raylib.

<p align="center"><img src="assets/figure/architecture.svg" width="100%" alt="Layered architecture"></p>

<details>
<summary><b>Screen flow</b></summary>
<p align="center"><img src="assets/figure/screen_flow.svg" width="70%" alt="Screen flow"></p>
</details>

<details>
<summary><b>One frame of a fight (activity diagram)</b></summary>
<p align="center"><img src="assets/figure/frame_pipeline.svg" width="60%" alt="Frame pipeline"></p>
</details>

### Object-oriented design

| Concept | Where |
|---|---|
| **Abstraction** | `Fighter` (pure virtual `specialAttack()`), `Screen`, `AIStrategy` |
| **Inheritance & polymorphism** | 8 fighter classes override `specialAttack()`; 11 screens override `update()` / `draw()`; 8 AI strategies |
| **Encapsulation** | HP, stamina and head/body/leg damage are private to `Fighter` and only change through `takeDamage()`, `spendStamina()`, `recoverStamina()` (clamped 0–100) |
| **Composition** | `Match` owns two `std::unique_ptr<Fighter>`, `CombatSystem`, `ComboSystem`s, `RoundManager`, `FightStatistics`, `AIController` |
| **Factory pattern** | `FighterFactory::create()` builds the concrete fighter from a roster index |
| **Strategy pattern** | `AIController` delegates decisions to the style's `AIStrategy`; the adaptive layer modifies the strategy's choices without replacing it |
| **Command abstraction** | Player keys (`SimpleControls` turns a `PadState` into a `FighterCommand`), player 2 and the AI all produce the same `FighterCommand`, so every rule applies equally to all of them |
| **Persistence** | `PlayerProfile` / `ChampionshipLadder` serialize to a small text file (records, mastery, settings, the championship run) |
| **State machine** | `FighterState` (Idle, Walking, Attacking, Guarding, Dodging, HitStun, Knockdown, Knockout, Victory) + attack phases |
| **RAII** | `Game`, `ResourceManager`, `AudioManager`, `FighterRenderer`, `SceneArt` acquire GPU/audio resources in constructors and release them in destructors |

## Play

Downloading from **[Releases](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.3.0)** is the recommended way to play — no build tools needed. A checkout can always be built as shown in [Build](#build).

| Platform | File | Run |
|---|---|---|
| **Windows 10/11** (64-bit) | `UFC_Championship_v2.3.0_Windows_x64.zip` | extract, double-click `UFC_Championship.exe` |
| **Ubuntu 22.04+** | `UFC_Championship_v2.3.0_Ubuntu.tar.gz` | `tar -xzf UFC_Championship_v2.3.0_Ubuntu.tar.gz && cd UFC_Championship && ./run.sh` |

On Windows, keep the `assets/` folder next to the executable.

Your records, mastery, settings and championship run are saved automatically to `%APPDATA%\UFC_Championship\profile.txt` (Windows) or `~/.local/share/UFC_Championship/profile.txt` (Ubuntu). A backup copy (`profile.txt.bak`) is kept and used automatically if the main file is ever damaged; if both are damaged, they are kept as `*.corrupt-<date>` files and the game tells you. Every fight is also appended to a local `playtest_log.csv` (length, how it ended, strikes) for playtests — nothing is uploaded. Delete both files, or use *Settings → Reset records*, to start over.

**Windows:** the executable is not code-signed, so Windows SmartScreen may show *"Windows protected your PC"* — click **More info → Run anyway**. If the browser blocks the download, choose **Keep**, or right-click the zip → **Properties → Unblock** before extracting.

**Ubuntu:** the package contains the source code and `run.sh`. The **first run** checks the build tools (and offers the `apt-get` command if something is missing), builds the game (a few minutes, no download needed — raylib is included) and starts it. **Later runs start immediately.** Use `./run.sh --rebuild` to rebuild. A desktop session (X11 or Wayland, also WSLg) with OpenGL 3.3 is required.

## Build

raylib 5.5 is downloaded automatically on the first configure.

**Windows** — Visual Studio 2022 (Desktop C++ workload), CMake ≥ 3.20:

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
build/Release/UFC_Championship.exe
```

**Ubuntu / Debian** — GCC 11+ and CMake ≥ 3.20. The easiest way is `./run.sh` (builds if needed, then runs). Manually:

```bash
sudo apt install build-essential cmake git libx11-dev libxrandr-dev libxinerama-dev                  libxcursor-dev libxi-dev libgl1-mesa-dev libasound2-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j$(nproc)
./build-linux/UFC_Championship
```

### Balance and tests

Fighter balance is checked with an AI-vs-AI simulator (`tools/balance_sim.cpp`, thousands of fights): every fighter's overall win rate at equal difficulty is between 40 % and 60 %, and the AI wins more often at each step from Easy to Champion. Results and the command to reproduce them are in [docs/BALANCE.md](docs/BALANCE.md). The playtest procedure for new players is in [docs/PLAYTEST.md](docs/PLAYTEST.md).

Run the logic tests (including scripted "real play" input tests) and the simulator:

```bash
build/Release/logic_tests.exe      # Windows
./build-linux/logic_tests           # Linux
./build-linux/balance_sim --quick   # balance report (omit --quick for the full run)
```

The executable is linked against the static MSVC runtime, so it runs on other Windows PCs without extra installs. A Release build also copies itself to the repository root as `UFC_Championship.exe`.

Optional command-line flags: `--demo` (AI plays the player side), `--capture <dir>` (scripted tour that saves screenshots), `--no-photos` (ignore `assets/portraits`), `--live` (host a local simulation server, see below), `--replay <trace>` (verified replay).

The advanced-rules tests and the advanced balance report:

```bash
build/Release/advanced_tests.exe          # Windows; ./build-linux/advanced_tests on Linux
build/Release/advanced_balance.exe        # AI-vs-AI statistics of the advanced rules (docs/BALANCE.md)
```

## Project structure

```
main.cpp                 entry point (creates Game)
include/                 public headers (Game, Screen, Fighter, Match, CombatSystem, ...)
src/                     class implementations (core: Match, Fighter, CombatSystem, AIController,
                         SimpleControls, Championship, PlayerProfile, ...)
src/fighters/            one .h/.cpp per fighter
src/screens/             MainMenu, FighterSelect, Loading, Battle, Result, HowToPlay,
                         Championship, Records, Settings, Tournament, KeyBindings
tests/logic_tests.cpp    headless unit tests for the core (Legacy rules)
tests/advanced_tests.cpp headless tests of the advanced rules, commentary and finishing replay
src/MatchAdvanced.cpp    advanced rules (stance, clinch, takedowns, ground, submissions, cage)
python/ufc_env/          Python Agent SDK (envs, agents, evaluation runner, viewer launcher)
python/src/bindings.cpp  pybind11 bindings of the C++ core (module ufc_env._core)
python/tests/            SDK tests (pytest)
python/ufc_env/zoo/      model zoo (baselines, DQN, PPO MLP/LSTM/Transformer, BC, CNN/ViT/multimodal)
examples/                first match, custom agent, PPO training, evaluation and benchmark configs,
                         custom fighters (examples/fighters/*.json)
pyproject.toml           SDK package build (scikit-build-core); the game build does not need it
assets/fighters/<id>/    painted sprites: key poses (idle, jab, cross, hook, kick, guard, hit, ...)
                         plus in-between frames <pose>_<n>.png (wind-up, half extension, walk cycle, fall)
assets/backgrounds/      arena background
assets/sounds/           music and sound effects
assets/figure/           README figures and screenshots
tools/                   balance simulator, FightEnv trace demo, sprite-sheet slicer, sound-effect synthesiser
docs/                    UML, SDK guide, research notes, balance report, playtest guide
```

## Research use

The game is the first stage of a **fighting-simulation research platform**. The combat core (`ufc_core`) has no graphics dependency, runs headless, and is deterministic for a given seed. Since v2.2.0 it is controllable from Python.

### Python Agent SDK (`ufc_env`)

Synchronous control in the style of CARLA's synchronous mode: Python receives both fighters' observations from the same pre-action state, computes both actions, submits them together and explicitly advances the simulation by one fixed 1/60 s control step. Simulation time never depends on inference time.

Install 2.4.0 from a checkout of this repository (needs a C++17 compiler and CMake; Windows x64 or Linux
x86_64, Python 3.11-3.13), or from a 2.4.0 wheel file once one is published. The published v2.3.0 wheels
([v2.3.0 release](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.3.0), not on PyPI) contain
the 2.3.0 SDK without the advanced rules and research tools. macOS is not supported: 2.3.0 failed part of
its tests there, and 2.4.0 has not been run on macOS (see docs/SDK.md "Platform support").

```bash
python -m pip install .                    # base SDK: numpy, gymnasium, pettingzoo
python -m pip install ".[train]"           # + PyTorch / Stable-Baselines3 / sb3-contrib for the model zoo
```

```python
from ufc_env.agents import ScriptedAgent, NativeAIAgent
from ufc_env.core import MatchSession

session = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent("Easy")))
session.reset(seed=0)                      # explicit seeds (including 0) are reproducible
while session.category == "running":       # "natural", "truncated" or "failed" when finished
    session.step()                           # both agents act on the same state, one control step
print(session.category, session.native.result())
session.close()
```

- **Environments** — a faithful low-level binding (`ufc_env._core.FightEnv`), a **Gymnasium** environment (one learning agent against a configured opponent; works in vectorized environments) and a **PettingZoo** parallel environment (both fighters), checked with the official API checkers. Automatic resets draw reproducible episode seeds from the environment's own seeded generator.
- **Agents** — implement `reset(seed, metadata)`, `act(observation)`, `close()`; load any importable class with `{"class": "package.module:Class", "kwargs": {...}, "checkpoint": "..."}` — no C++ changes, any ML framework. Built-ins: scripted, native AI (fixed or adaptive; *privileged reference opponent*, it reads more than the public observation), and a Stable-Baselines3 policy loader that checks the observation/action schema of a checkpoint and runs on an explicitly chosen `cpu` / `cuda` / `cuda:N` device.
- **Live control** — `ufc-server` (headless) or `UFC_Championship --live` (in the game window) hosts matches; `ufc_env.client.SimulationClient` lets one or two Python programs control the fighters, against each other or against the built-in AI. Duplicate or stale requests never advance a match twice, and waiting for a slow model freezes simulated time instead of skipping it. [docs/LIVE_SIMULATION.md](docs/LIVE_SIMULATION.md), [docs/PROTOCOL.md](docs/PROTOCOL.md).
- **Evaluation** — `ufc-eval init` writes a starter configuration, `ufc-eval plan` shows the exact schedule with stable `gameplay:` ids, and `ufc-eval run config.toml --out DIR --workers N` plays every matchup over seed lists with side and fighter swaps on N CPU processes (same schedule and results for every N), recording engine/build/schema versions, seeds, policies and checkpoint hashes, per-match CSV/JSONL and a summary with Wilson intervals and paired side-swap statistics. Truncations and failures are reported separately, never as draws. It never touches the player profile. `ufc-eval export` makes a sharing copy without your local paths. [docs/PARALLEL_SIMULATION.md](docs/PARALLEL_SIMULATION.md).
- **Models and results** — `ufc-models` is a local JSON registry of your models (hashes, schemas, training metadata, information access); `ufc-dashboard` turns run directories into an offline HTML report or a 127.0.0.1 page. [docs/MODEL_REGISTRY.md](docs/MODEL_REGISTRY.md), [docs/EXPERIMENT_DASHBOARD.md](docs/EXPERIMENT_DASHBOARD.md).
- **Training** — `examples/train_ppo.py` and the vectorized `examples/train_ppo_parallel.py --envs 4` train PPO (Stable-Baselines3, MLP) through the Gymnasium adapter on your CPU or GPU, then save, reload and evaluate the policy with the same runner. They demonstrate the workflow; they are not strong fighters.
- **Advanced rules and SDK v2** *(2.4.0)* — `MatchSession(..., ruleset="advanced")` (also Gymnasium, PettingZoo, live, evaluation) selects the advanced rules with observation schema 2 (164 values), action schema 2 (adds grappling, stance switch and feint) and `reward_v2`. Legacy stays the default and is bit-for-bit unchanged. [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md), [docs/OBSERVATION_SCHEMA_V2.md](docs/OBSERVATION_SCHEMA_V2.md), [docs/ACTION_SCHEMA_V2.md](docs/ACTION_SCHEMA_V2.md), [docs/REWARD_DESIGN.md](docs/REWARD_DESIGN.md).
- **Visual and multimodal observations** *(2.4.0)* — `observation_mode="rgb"`, `"multimodal"` or `"semantic"`: frames of the actual game scene drawn by a CPU rasterizer from the authoritative state (rendering never changes the match), plus versioned perturbations for robustness tests. [docs/VISUAL_OBSERVATIONS.md](docs/VISUAL_OBSERVATIONS.md).
- **Model zoo, self-play, league and benchmarks** *(2.4.0)* — `ufc-zoo` trains DQN, PPO (MLP / LSTM / Transformer), behaviour cloning and CNN / ViT / multimodal PPO on the CPU with full manifests; `ufc-selfplay` trains against frozen snapshots of itself; `ufc-league` runs round robins and knockouts with Elo; `ufc-bench` runs clean, robustness, generalization and adaptation conditions with shared metrics and confidence intervals. [docs/MODEL_ZOO.md](docs/MODEL_ZOO.md), [docs/SELF_PLAY.md](docs/SELF_PLAY.md), [docs/AI_LEAGUE.md](docs/AI_LEAGUE.md), [docs/BENCHMARK_PROTOCOL.md](docs/BENCHMARK_PROTOCOL.md).
- **Watching** — every SDK, evaluation or live run can be recorded as a `.ufctrace`. `UFC_Championship --replay match.ufctrace` (or `ufc-watch match.ufctrace --game PATH`) re-simulates it through the same `FightEnv` and checks the recorded state hash at every step while rendering; the exit code tells whether the replay was verified (0), mismatched (3), could not be loaded (2) or was interrupted (4).

<p align="center"><img src="assets/figure/screenshots/sdk_replay.png" width="80%" alt="A Python-controlled match replayed and verified in the game"></p>

**No paid infrastructure.** Simulation, training, inference, the live server, evaluation, the dashboard and data processing all run on the researcher's own computer and work offline after installation (checked with network access blocked, see [docs/SDK.md](docs/SDK.md#offline-use)). There is no hosted service, account, API key, telemetry or automatic upload. Results are local files (JSON, JSONL, CSV, traces).

Full guide — installation and platform support, observation and action schemas, seeding, termination/truncation/failure, rewards, evaluation output, devices, reproducibility limits: **[docs/SDK.md](docs/SDK.md)**; what was actually tested: **[docs/SDK_VERIFICATION.md](docs/SDK_VERIFICATION.md)**; reproducibility: **[docs/REPRODUCIBILITY.md](docs/REPRODUCIBILITY.md)**. Measured reference results (corrected in 2.2.1): scripted agent vs native AI Easy / Normal / Hard = 89.6 % / 20.8 % / 0 % wins, 96 unique matches per opponent (384 unique configurations; the v2.2.0 report also counted 288 repeated executions of identical configurations - see the SDK guide).

### Native tools

- `FightEnv` / `simulateBout()` in C++ — gym-style stepping and complete AI-vs-AI fights.
- `OpponentModel` — decayed habit statistics of a fighter; the basis of the adaptive AI.
- `tools/balance_sim` — thousands of fights for balance, difficulty, corner-bias and adaptive-vs-fixed experiments ([docs/BALANCE.md](docs/BALANCE.md)).
- `tools/fight_env_demo trace.csv` — per-step CSV trace of a scripted fight.

Reproducibility: traces recorded on Windows (MSVC) replayed with all state hashes matching on Ubuntu (GCC) in our tests; this is verified for the builds listed in the SDK guide, not promised for every compiler or platform. Details: [docs/RESEARCH.md](docs/RESEARCH.md).

## Assets & credits

- **Fighter sprites and arena background** are painted 2D art, post-processed with `tools/slice_sprites.py` (chroma key, slicing, baseline alignment).
- **Music** (`menu_music`, `battle_music`, `victory_music`) was generated by the author with Suno on a paid (Pro) plan. Prompts are in [docs/MUSIC.md](docs/MUSIC.md).
- **Sound effects** are synthesised from scratch by `tools/gen_sounds.py`.
- **Fonts**: [Barlow](https://github.com/jpt/barlow) (SIL Open Font License, `assets/fonts/OFL.txt`) is bundled for Linux; on Windows the system Segoe UI is used.
- **Fighter photos** are *not* included in this repository. Put `<id>.png` files (e.g. `topuria.png`) into `assets/portraits/` to show photos on the menus; otherwise portraits are rendered from the sprites.

## Purpose, license and third-party rights

**Purpose.** This is a **non-commercial** research and educational project. It is developed as a fighting-simulation research platform (adaptive and learning fighter AI) and as a programming reference. It is not sold, has no advertising, in-app purchases or other monetization, and will not be commercialized.

**What the Apache License 2.0 covers.** The [Apache License 2.0](LICENSE) applies only to the **original work of the author**: the source code, build scripts, tools, tests and documentation written for this project. See also [NOTICE](NOTICE).

**What it does not cover — third-party rights.** The license grants **no rights** to anything owned by third parties, in particular:

- **Trademarks** — "UFC", "Ultimate Fighting Championship", the octagon presentation and related names and logos are trademarks of their respective owners (Zuffa, LLC / TKO Group Holdings). Any other product names mentioned are trademarks of their owners.
- **Names and likenesses of real athletes** — the fighter names, nicknames and the painted characters that depict them refer to real people. Their names, likenesses and publicity rights belong to those individuals. Fighter ratings are fictional game values, not real assessments.
- **Bundled third-party material** — the Barlow fonts are licensed under the SIL Open Font License (`assets/fonts/OFL.txt`); raylib is licensed under the zlib license.

These references are used **only descriptively, for non-commercial research and education**. This project is **not affiliated with, sponsored or endorsed by** the UFC, Zuffa, LLC, TKO Group Holdings, Electronic Arts or any athlete. No photographs of real people are included in this repository or in the release packages.

**If you reuse this project**, you are responsible for the third-party rights above: remove or replace the trademarks, names and character art before any use that is not non-commercial research or education, and never use them to imply endorsement.

**Rights holders.** If you own rights in any of this material and object to its use, please open an issue on this repository; the material will be removed or replaced promptly.

This section describes the intent and scope of the project; it is not legal advice.
