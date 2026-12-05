<div align="center">

<img src="assets/figure/logo.png" width="140" alt="Logo">

# UFC: Octagon Championship

**A 2D real-time MMA fighting game written in modern C++17 with raylib**

Eight fighters with their own styles and signature moves · real-time striking with stamina, guard, dodges and counters · combinations · body-part damage · style-based AI with four difficulty levels · **championship mode** · **local 2-player versus** · **career records and fighter mastery** · beginner-friendly **4-button controls** and gamepad support

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![raylib](https://img.shields.io/badge/raylib-5.5-black)
![CMake](https://img.shields.io/badge/CMake-3.20%2B-064F8C?logo=cmake&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-10%2F11-0078D6?logo=windows&logoColor=white)
![Ubuntu](https://img.shields.io/badge/Ubuntu-22.04%2B-E95420?logo=ubuntu&logoColor=white)
![License](https://img.shields.io/badge/license-Apache--2.0-D20A0A)

<a href="https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.0.2"><img src="https://img.shields.io/badge/Download-v2.0.2-D20A0A?style=for-the-badge&logo=github&logoColor=white" alt="Download v2.0.2"></a>

**Recommended:** download the ready-to-play build from the **[Releases page](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.0.2)** — `.zip` for Windows, `.tar.gz` (with a one-step `run.sh`) for Ubuntu.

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
| **Presentation** | Broadcast-style HUD, painted fighter sprites, fight-night arena, hit sparks, screen shake, KO slow motion, dynamic camera zoom, crowd ambience and an original soundtrack. |

## Screenshots

| Main menu | Championship: road to the title |
|---|---|
| ![Main menu](assets/figure/screenshots/main_menu.png) | ![Championship](assets/figure/screenshots/championship.png) |
| **Local versus (2 players)** | **Records & fighter mastery** |
| ![Versus](assets/figure/screenshots/versus.png) | ![Records](assets/figure/screenshots/records.png) |
| **Fighter select** | **Result, statistics & mastery XP** |
| ![Fighter select](assets/figure/screenshots/fighter_select.png) | ![Result](assets/figure/screenshots/result.png) |

<p align="center"><img src="assets/figure/screenshots/battle_2.png" width="100%" alt="Knockdown"></p>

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
| **Inheritance & polymorphism** | 8 fighter classes override `specialAttack()`; 9 screens override `update()` / `draw()`; 8 AI strategies |
| **Encapsulation** | HP, stamina and head/body/leg damage are private to `Fighter` and only change through `takeDamage()`, `spendStamina()`, `recoverStamina()` (clamped 0–100) |
| **Composition** | `Match` owns two `std::unique_ptr<Fighter>`, `CombatSystem`, `ComboSystem`s, `RoundManager`, `FightStatistics`, `AIController` |
| **Factory pattern** | `FighterFactory::create()` builds the concrete fighter from a roster index |
| **Strategy pattern** | `AIController` delegates decisions to the style's `AIStrategy` |
| **Command abstraction** | Player keys (`SimpleControls` turns a `PadState` into a `FighterCommand`), player 2 and the AI all produce the same `FighterCommand`, so every rule applies equally to all of them |
| **Persistence** | `PlayerProfile` / `ChampionshipLadder` serialize to a small text file (records, mastery, settings, the championship run) |
| **State machine** | `FighterState` (Idle, Walking, Attacking, Guarding, Dodging, HitStun, Knockdown, Knockout, Victory) + attack phases |
| **RAII** | `Game`, `ResourceManager`, `AudioManager`, `FighterRenderer`, `SceneArt` acquire GPU/audio resources in constructors and release them in destructors |

## Play

Downloading from **[Releases](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.0.2)** is the recommended way to play — no build tools needed.

| Platform | File | Run |
|---|---|---|
| **Windows 10/11** (64-bit) | `UFC_Championship_v2.0.2_Windows_x64.zip` | extract, double-click `UFC_Championship.exe` |
| **Ubuntu 22.04+** | `UFC_Championship_v2.0.2_Ubuntu.tar.gz` | `tar -xzf UFC_Championship_v2.0.2_Ubuntu.tar.gz && cd UFC_Championship && ./run.sh` |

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

Optional command-line flags: `--demo` (AI plays the player side), `--capture <dir>` (scripted tour that saves screenshots), `--no-photos` (ignore `assets/portraits`).

## Project structure

```
main.cpp                 entry point (creates Game)
include/                 public headers (Game, Screen, Fighter, Match, CombatSystem, ...)
src/                     class implementations (core: Match, Fighter, CombatSystem, AIController,
                         SimpleControls, Championship, PlayerProfile, ...)
src/fighters/            one .h/.cpp per fighter
src/screens/             MainMenu, FighterSelect, Loading, Battle, Result, HowToPlay,
                         Championship, Records, Settings
tests/logic_tests.cpp    headless unit tests for the core
assets/fighters/<id>/    painted sprites: key poses (idle, jab, cross, hook, kick, guard, hit, ...)
                         plus in-between frames <pose>_<n>.png (wind-up, half extension, walk cycle, fall)
assets/backgrounds/      arena background
assets/sounds/           music and sound effects
assets/figure/           README figures and screenshots
tools/                   balance simulator, sprite-sheet slicer, sound-effect synthesiser
docs/                    UML, balance report, playtest guide
```

## Assets & credits

- **Fighter sprites and arena background** are painted 2D art, post-processed with `tools/slice_sprites.py` (chroma key, slicing, baseline alignment).
- **Music** (`menu_music`, `battle_music`, `victory_music`) made with Suno (Pro plan, commercial use). Prompts are in [docs/MUSIC.md](docs/MUSIC.md).
- **Sound effects** are synthesised from scratch by `tools/gen_sounds.py`.
- **Fonts**: [Barlow](https://github.com/jpt/barlow) (SIL Open Font License, `assets/fonts/OFL.txt`) is bundled for Linux; on Windows the system Segoe UI is used.
- **Fighter photos** are *not* included in this repository. Put `<id>.png` files (e.g. `topuria.png`) into `assets/portraits/` to show photos on the menus; otherwise portraits are rendered from the sprites.

## Disclaimer

This is a non-commercial university project (Object-Oriented Programming, 2026). It is not affiliated with, endorsed by or connected to the UFC, Zuffa LLC, Electronic Arts or any athlete. Fighter names are used for educational purposes only; all trademarks belong to their respective owners.

## License

Code is released under the [Apache License 2.0](LICENSE).
