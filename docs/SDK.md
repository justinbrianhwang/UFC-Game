# Python Agent SDK 2.4.0

This is an unofficial, non-commercial research and education platform. It is not
endorsed by UFC, Zuffa, TKO, or any athlete. Apache-2.0 covers original code, not
third-party names, likenesses, trademarks, photos, or assets. See README and NOTICE.
The Python SDK contains no assets and never reads or writes the game profile.

Everything in this SDK runs on your own computer: simulation, training, inference, evaluation, the
live server and the dashboard. No account, API key, hosted service, paid GPU or upload is involved,
and nothing is sent anywhere (see "Offline use" below).

New in 2.4.0 (each has its own guide): the optional advanced ruleset `advanced-1` with observation schema 2,
action schema 2 and `reward_v2` ([COMPATIBILITY.md](COMPATIBILITY.md), [ADVANCED_COMBAT.md](ADVANCED_COMBAT.md),
[OBSERVATION_SCHEMA_V2.md](OBSERVATION_SCHEMA_V2.md), [ACTION_SCHEMA_V2.md](ACTION_SCHEMA_V2.md),
[REWARD_DESIGN.md](REWARD_DESIGN.md)); RGB, multimodal and semantic observations with perturbations
([VISUAL_OBSERVATIONS.md](VISUAL_OBSERVATIONS.md), [ROBUSTNESS.md](ROBUSTNESS.md)); the model zoo, self-play,
league and benchmark tools ([MODEL_ZOO.md](MODEL_ZOO.md), [SELF_PLAY.md](SELF_PLAY.md),
[AI_LEAGUE.md](AI_LEAGUE.md), [BENCHMARK_PROTOCOL.md](BENCHMARK_PROTOCOL.md)); custom fictional fighters
([CUSTOM_FIGHTERS.md](CUSTOM_FIGHTERS.md)); reproducibility rules ([REPRODUCIBILITY.md](REPRODUCIBILITY.md)).
Everything below about the Legacy ruleset (schema 1) is unchanged from 2.3.0 and stays the default.

```python
from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.zoo.baselines import RuleBasedAgent

s = MatchSession(7, 1, agents=(RuleBasedAgent(), NativeAIAgent("Easy")), ruleset="advanced")
s.reset(seed=20000)
while s.category == "running":
    t = s.step()                      # t.info["grappling"], t.info["events"], t.info["reward_components"]
print(s.native.result(), s.native.grappling(0)["takedowns_landed"])
```

New in 2.3.0 (each has its own guide): live control of a running match from Python, also watched in
the game window ([LIVE_SIMULATION.md](LIVE_SIMULATION.md), [PROTOCOL.md](PROTOCOL.md)); parallel
evaluation and vectorized training ([PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md)); a local model
registry ([MODEL_REGISTRY.md](MODEL_REGISTRY.md)); an offline experiment dashboard
([EXPERIMENT_DASHBOARD.md](EXPERIMENT_DASHBOARD.md)). Included stabilization work (prepared as 2.2.2,
not released separately): seeded PettingZoo resets, editable installs from non-ASCII paths,
`ufc-eval plan` / `init`, stable `gameplay:` trace selectors, `ufc-eval export`, explicit CPU/CUDA devices.

## Installation and build

Python 3.11 or newer is required. The base package depends on NumPy, Gymnasium and
PettingZoo. Torch and Stable-Baselines3 are only needed for the `train` extra
(`stable-baselines3>=2.4`, `torch>=2.0`; the oldest allowed combination was tested, see below).
The combat implementation is the C++17 `ufc_core`; Python does not implement combat.
The SDK needs no raylib, window, display server, audio device, or game installation.
The ordinary game has `UFC_BUILD_PYTHON=OFF` and does not require Python.

Commands installed with the wheel: `ufc-eval` (plan / run / summarize / replay / dedupe / export / init),
`ufc-server` (local live server), `ufc-watch` (open a trace in the game), `ufc-dashboard`, `ufc-models`, and
since 2.4.0 `ufc-zoo` (train / smoke), `ufc-selfplay`, `ufc-league`, `ufc-bench` (the last three need the
`train` extra only when a participant is a learned model). Extras: `train` (stable-baselines3 >= 2.4,
torch >= 2.0, sb3-contrib >= 2.4), `visual` (pillow, only for saving frames as image files), `dev` (pytest).
The wheels contain no game assets (77 MB); RGB observations use the painted sprites when `UFC_ASSETS_DIR`
(or `VisualConfig(assets_dir=...)`) points to the game's `assets/` folder, otherwise the renderer draws the
same scene with procedural figures (documented in VISUAL_OBSERVATIONS.md).

### Platform support (v2.4.0)

The SDK (Python wheel) and the game (graphical executable) are separate. The SDK is headless and needs
no display; the game needs a desktop session with OpenGL 3.3. macOS rows below are about the SDK only:
there is no macOS game package and the game has not been built or run on macOS.

"Executed" means a wheel was built from the sdist with `cibuildwheel` (the same configuration the
workflow uses), installed in a new virtual environment and tested from outside the source tree. For 2.4.0
this was done locally only; the GitHub workflow (`.github/workflows/wheels.yml`, manual trigger) was not
run. In 2.3.0 that workflow passed for Windows and manylinux and failed its tests on macOS (macOS C++
standard library and Apple Silicon arithmetic, not the build setup); 2.4.0 was not built or run on macOS at
all, so macOS remains unsupported.

| OS / architecture | Python | Compiler | Status | Evidence |
|---|---|---|---|---|
| Windows 10/11 x64 | 3.11, 3.12, 3.13 | MSVC 19.50 | **executed** (each wheel tested in the build and again in a fresh environment; full suite with training on cp311, also with the oldest allowed dependency versions) | [SDK_VERIFICATION.md](SDK_VERIFICATION.md#v240-release-candidate-verification) |
| Linux x86_64 manylinux_2_28 (glibc >= 2.28) | 3.11, 3.12, 3.13 | GCC 14.2.1 (gcc-toolset-14 in the official manylinux_2_28 image) | **executed** (built and tested in the image; installed and tested on AlmaLinux 8.10 / glibc 2.28 in a container without network; cp312 also on Ubuntu 24.04) | same |
| macOS x86_64 / arm64 | 3.11, 3.12, 3.13 | Apple Clang | **not supported**: 2.4.0 not built or run on macOS (no macOS machine; the free GitHub runners were not used for 2.4.0); 2.3.0 failed part of its tests there | [SDK_VERIFICATION.md](SDK_VERIFICATION.md#v230-release-checks) |
| CUDA (any OS) | | | **not run**: no NVIDIA GPU was available; only the "CUDA requested but unavailable" error path is tested | |

The Linux wheels are real manylinux wheels: built inside the official `quay.io/pypa/manylinux_2_28_x86_64`
image and repaired with `auditwheel repair --plat manylinux_2_28_x86_64`. auditwheel tags them
`manylinux_2_27_x86_64.manylinux_2_28_x86_64` (the extension needs nothing newer than glibc 2.27) and
the extension links only the C/C++ runtime (`libstdc++`, `libgcc_s`, `libm`, `libc`); it has no GUI
dependency. The plain `linux_x86_64` wheels of the 2.3.0 release candidate (built on Ubuntu 24.04,
glibc 2.39) are not part of the release.

The Windows wheels link the Microsoft C++ runtime dynamically (`/MD`). Python itself ships
`vcruntime140.dll`; `msvcp140.dll` is bundled in the wheel (`ufc_env.libs/`, name-mangled by `delvewheel`,
which cibuildwheel runs on Windows), so no separate Visual C++ Redistributable is needed. `delvewheel` also
writes a diagnostic file (`*.dist-info/DELVEWHEEL`) containing the build machine's command line and paths;
for the local release wheels it was removed afterwards (unpack, delete that one file, repack with
`wheel pack`, every other file byte-identical) and the result was tested again.

### Install

From a release wheel (Windows PowerShell; pick the file for your Python version):

```powershell
py -3.12 -m venv .venv
.venv\Scripts\python.exe -m pip install ufc_env-2.4.0-cp312-cp312-win_amd64.whl
.venv\Scripts\python.exe -c "import ufc_env, ufc_env._core as c; print(ufc_env.__version__, c.build_id())"
```

Linux x86_64 (any distribution with glibc 2.28 or newer and Python 3.11-3.13):

```bash
python3.12 -m venv .venv
.venv/bin/python -m pip install ufc_env-2.4.0-cp312-cp312-manylinux_2_27_x86_64.manylinux_2_28_x86_64.whl
```

The 2.4.0 wheel files are attached to the [v2.4.0 release](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.4.0); the 2.3.0 wheels (without the
advanced rules and research tools) remain on the
[v2.3.0 release](https://github.com/justinbrianhwang/UFC-Game/releases/tag/v2.3.0). Neither is on PyPI.
Without a wheel file, build and install from a checkout with `python -m pip install .` (see below; add
`".[train]"` for the model zoo). On macOS a checkout may build, but results there are not verified (see the
table above).

Training extra (Stable-Baselines3 + PyTorch, CPU build shown; pick a CUDA build of PyTorch to train on
your own NVIDIA GPU):

```bash
.venv/bin/python -m pip install torch --index-url https://download.pytorch.org/whl/cpu
.venv/bin/python -m pip install stable-baselines3
```

Without cloning the repository you can still start an evaluation:

```bash
ufc-eval init --out my_eval.toml       # a valid starter configuration from the installed package
ufc-eval plan my_eval.toml             # the exact schedule, pair ids and gameplay ids
ufc-eval run my_eval.toml --out runs/first --workers 2
```

### Build from source

```bash
python -m pip install build
python -m build                    # sdist, then a wheel built from that sdist
python -m pip install dist/ufc_env-2.4.0-*.whl
```

Set `UFC_GIT_DESCRIBE` (for example to the release commit) when building from the sdist; otherwise
`build_id()` reports `unknown` for the commit because the sdist contains no git metadata.

### Editable installs (`pip install -e .`)

Supported, including checkouts whose path contains non-ASCII characters and spaces on Windows systems
with a legacy code page (for example Korean Windows, CP949, Python 3.11/3.12 with UTF-8 mode off).
Before 2.2.2 this failed: Python before 3.13 reads `.pth` files in the locale encoding, and the editable
`.pth` written by scikit-build-core contains the raw UTF-8 checkout path, so the environment's
interpreter could not even start. The project now builds through a thin in-tree PEP 517 backend
(`python/build_backend/ufc_build_backend.py`) that rewrites only that path line as an ASCII-escaped
Python statement with the same effect and updates the wheel's `RECORD` hash, so `pip uninstall`
removes it normally. No system setting, code page, `site.py` or third-party package is changed.
Verified lifecycle (Python 3.11, cp949, UTF-8 mode off, path with Hangul and a space): install, import
from elsewhere, first match, a new and an edited source module picked up without reinstalling,
uninstall (the `.pth` and hook removed, interpreter still starts), reinstall, and a regular wheel install.

### Offline use

After installation nothing needs the Internet. `tools/offline_check.py` runs the whole workflow - local
server and a Python agent playing a recorded live match, parallel evaluation with 2 workers, training
and reloading a small SB3 policy on the CPU, the model registry, the dashboard (file and 127.0.0.1
server) and `ufc-eval export` - while a Python audit hook in every process refuses any connection or
name lookup that is not loopback. It passed with zero refused attempts (Windows, Python 3.11). The hook
only sees Python code. On Linux the same workflow, the first match and the test suite were also run in a
container without any network interface except loopback (`docker run --network none`, glibc 2.28), which
covers native code as well; on Windows no OS-level isolation was tested. Repeated for 2.4.0 with the final
wheels: `offline_check.py --with-training` on Windows (zero refused attempts), and on Linux the first
match, the offline workflow, `ufc-eval run --workers 2`, the test suite and the cross-interface check in a
`--network none` container for cp311 / cp312 / cp313. Training never downloads a model: every zoo family
starts from randomly initialised weights.

## First match and custom agents

Executed example:

```powershell
.venv-sdk/Scripts/python.exe examples/first_match.py
```

It uses `examples/custom_agent.py`, resets with explicit seed 0, plays a complete
match against adaptive Normal native AI, writes `runs/first_match.ufctrace`, and
verifies every replay hash. The measured run ended naturally in a side-1 KO after
2,512 control steps, with all 2,512 hashes verified.

The same session pattern as a minimal script (executed with the installed Windows 3.11 wheel;
it ended naturally, side 0 by KO in round 1):

```python
from ufc_env.agents import ScriptedAgent, NativeAIAgent
from ufc_env.core import MatchSession

session = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent("Easy")))
observations = session.reset(seed=0)
while session.category == "running":
    transition = session.step()
print(session.category, session.native.result(), session.returns)
session.close()
```

Each agent implements `reset(seed, metadata)`, `act(observation)`, and `close()`.
Reset all counters, RNGs, recurrent state and learned opponent history at each match.
Use a private `numpy.random.default_rng(seed)`, not NumPy's global RNG. Agent instances
are separate per side; the runner constructs fresh instances per match. Declare
`carries_state_across_matches` if intentional persistence is relevant. The standard
runner still creates fresh objects; persistence through files or external services
is the policy author's responsibility to declare and record.

`AgentObservation.vector` is a read-only float32 snapshot; `to_dict()` returns the
same normalized values with flattened field names. The custom example uses only
that interface. There is no opponent pending action, native environment reference,
or combat RNG in an ordinary observation. Both agents see the same pre-action state;
both outputs are validated before either is submitted; then the core advances once.
An agent exception or malformed action fails the episode without advancing that step.
`time.perf_counter()` measures each call's latency but never changes simulation dt.

`load_agent({"class": "package.module:ClassName", "kwargs": {...}, "checkpoint": ...})`
loads trusted Python code. These are plugins, not sandboxed adversarial policies.
Checkpoint is passed as a constructor argument; unknown spec fields are rejected.
Place custom classes in an importable installed module. `NoopAgent`, `ScriptedAgent`,
`NativeAIAgent`, and `SB3PolicyAgent` live in `ufc_env.agents`.

Native AI is a **privileged reference opponent**, fixed or adaptive. It reads
current attack range/startup/target/grapple data and, for adaptation, special-chain
status and precise dodge elapsed time that ordinary agents do not receive. See
[RESEARCH.md](RESEARCH.md#sdk-information-access-v220). A reset rebuilds the entire
controller and its OpponentModel. It gets no pending opponent action or combat RNG.
It acts at 60 Hz in the SDK; in-game Exhibition runs AI at 120 Hz inside Match.
Comparisons must identify this privileged access and control frequency.

## Observation schema 1

`ufc_env.schema.observation_spec()` is the machine-readable source for names, exact
order, dtype, shape, ranges and normalization. The vector has **109 float32 values**:
51 for self, 51 for opponent, then seven round fields. All quantities are clipped
into their documented bounds. This is a partially observed structured-state contract;
it is **not asserted to be Markov**.

For each of self and opponent, in order:

| Fields | Count | Normalization / encoding |
| --- | ---: | --- |
| signed_distance | 1 | Displacement from this fighter to the other, projected onto the observing fighter's facing, divided by 1420, clipped to [-1,1] |
| wall_behind, wall_ahead | 2 | Distances to arena walls along observer's facing, divided by 1420 |
| health, stamina, head_damage, body_damage, leg_damage | 5 | Divide by 100, clip to [0,1] |
| state | 9 | One-hot Idle, Walking, Attacking, Guarding, Dodging, HitStun, Knockdown, Knockout, Victory |
| phase | 4 | One-hot None, Startup, Active, Recovery |
| attack | 12 | One-hot none, Jab, Cross, Hook, Uppercut, BodyPunch, LowKick, MiddleKick, HighKick, Takedown, Clinch, Special |
| phase_progress | 1 | Already [0,1] |
| special_cooldown | 1 | Seconds / 30, clipped to [0,1] |
| knockdowns | 1 | Knockdowns suffered / 4, clipped to [0,1] |
| guarding, dodging | 2 | Flags derived from fighter state |
| stats | 5 | Power, speed, stamina, defense, grappling / 100 |
| style | 8 | One-hot PressureBoxer, CounterStriker, PocketBoxer, AllRounder, VolumeStriker, PowerStriker, Grappler, Wrestler |

The final fields are round / 5, max_rounds / 5, round_time_left / 60, then one-hot
Intro, Fighting, Break, Finished. Both sides have positive self.signed_distance;
the opponent's corresponding displacement has the opposite sign in the observer's
coordinate system. Walls for both fighters use the same observer-facing axis.
The attack one-hot is `none` when phase is None. During specials, the observed attack
is the current core attack step, not a newly invented special identifier.

Omitted information includes attack-buffer contents/expiry, invulnerability and stun
timers, exact dodge elapsed time, attack-hit status, pending special-chain steps,
exhaustion latch, regeneration delay, combo state, AI internals and opponent models.
Round intro/break elapsed timers are also omitted; round_time_left is the fight clock.
Static roster data is returned by `_core.roster()` and contains id/name/style/stats.
No mutable Fighter or Match is exposed through Python bindings.

## Action schema 1

The training action space is `MultiDiscrete([3, 2, 2, 12, 3])`, in this exact order:

| Axis | Values |
| --- | --- |
| move | 0 backward, 1 neutral, 2 forward |
| guard | 0 off, 1 on |
| dash | 0 off, 1 on |
| strike | 0 none, 1 Jab, 2 Cross, 3 Hook, 4 Uppercut, 5 BodyPunch, 6 LowKick, 7 MiddleKick, 8 HighKick, 9 Takedown, 10 Clinch, 11 Special |
| dodge | 0 none, 1 slip, 2 duck |

For `MatchSession` and ordinary agent outputs, a dict or `_core.FighterCommand`
can instead contain `moveDir`, `fastStep`, `guard`, `slip`, `duck`, `hasAttack`,
`attack`, `special`. Omitted fields have the native neutral defaults. `moveDir` is
finite in [-1,1], **ego-centric**, with +1 toward the opponent. Booleans accept only
bool or integer 0/1. `attack` accepts AttackType or an integer 0..10 (Jab..Special).
The Count enum is not an action. Unknown fields, wrong dimensions, floating-point
training indices, bad enums, and nonfinite movement raise `InvalidActionError` at
the validation boundary. Session failures wrap this in `AgentFailure` and set the
category to failed. A valid recovery-phase strike is allowed; the core buffers or
ignores it according to existing rules. Validation never enforces tactical legality.

Movement, guard and dash are sustained across the internal substeps. Strike,
special, slip and duck are edges on the first substep only. Every submitted control
step may contain a fresh edge; repeating strike=Jab means repeated attempts each
60 Hz control step, not one keydown held forever. Guard plus strike and simultaneous
edge fields follow the core's existing priority (special before ordinary strike,
slip before duck when the slip succeeds).

`to_native(action, facing)` copies and converts movement using the **pre-action**
facing. Direct `_core.FightEnv.step()` is the faithful native boundary and expects
screen-space commands; it does not perform the high-level ego conversion. Its default
dt is float32 1/60; an explicit dt is accepted for low-level experiments. Session,
Gymnasium and PettingZoo always use 1/60. Match internally substeps at at most 1/120.

## Seeding, reset and independent matches

`MatchSession.reset(seed=int)` accepts uint64 seeds including 0. It maps the explicit
root directly with `_core.native_seed_for`: add `0x9e3779b97f4a7c15`, apply the
SplitMix64 finalizer, take low 32 bits, replace a zero output with `0x6d2b79f5`.
Thus explicit seed 0 is deterministic and never reaches the legacy zero sentinel.
`seed=None` draws a fresh 64-bit root with `secrets.randbits` and records it.
The low-level `_core.FightEnv.reset(native_seed)` and legacy C++ Match keep raw
seed 0 = random; use `native_seed_for` or the session for reproducible Python work.
NativeController also takes a raw native seed; NativeAIAgent maps its policy seed.

`numpy.random.SeedSequence(root).spawn(3)` provides separate environment-wrapper,
policy A, and policy B streams. All effective seeds are recorded. The environment
child stream is reserved for wrapper randomness; the combat RNG uses the mapped
root. Evaluation keeps each policy seed with its agent when sides swap. Reset
rebuilds the native match and resets policies, counters, latency samples and returns.
Native adaptive history and recurrent states do not survive independent matches.
Use independent sessions per worker. A single native session/controller must not
be accessed concurrently from multiple threads. C++ stepping releases the GIL.

**Gymnasium automatic resets (fixed in 2.2.1).** `UFCGymEnv.reset(seed=n)` plays episode seed `n`
(unchanged) and also (re)initialises the wrapper RNG `env.np_random`. `reset()` without a seed now draws
the next episode seed from that RNG, as Gymnasium specifies: two environments reset with the same seed
and the same reset schedule play the same sequence of episodes, and each automatic reset advances the
sequence. An environment that was never seeded initialises its RNG from OS entropy on its first reset.
`info["seeds"]["episode_seed_source"]` is `"explicit"` or `"wrapper_rng"`. In 2.2.0 an unseeded
`reset()` after a seeded one drew fresh OS entropy, so multi-episode runs that relied on automatic resets
were not reproducible. Runs that passed an explicit seed to every reset were not affected - this includes
`examples/train_ppo.py` (its `TrainingSeeds` wrapper passes explicit episode seeds) and every `ufc-eval`
match. `MatchSession.reset(None)` keeps its documented "new random match" behaviour.

**PettingZoo automatic resets (fixed in 2.2.2).** `UFCParallelEnv` follows the same rules: `reset(seed=n)`
plays episode seed `n` (0 included) and seeds the environment's own generator from `n`; `reset()` draws the
next episode seed from that generator, so equal initial seeds and reset schedules give equal episode
sequences, an explicit seed later restarts the sequence, and an environment that was never seeded
initialises its generator once from OS entropy. Every instance owns its generator (two environments
stepped alternately do not influence each other). `infos[agent]["seeds"]` contains the episode seed
actually played (`root`), the native and policy seeds and `episode_seed_source`. Verified with
PettingZoo's `parallel_api_test` and `parallel_seed_test` plus tests for long reset sequences, seed 0,
reseeding and interleaved instances.

**Vectorized environments.** In the Gymnasium adapter the seed values in `info["seeds"]` are an `int`
subclass (`ufc_env.gym_env.Seed`): they behave as ordinary integers (arithmetic, `json.dumps`), but
Gymnasium's vector environments store them in object arrays instead of int64 arrays, which would
overflow for uint64 seeds >= 2**63 (half of all generator-drawn seeds; found while testing 2.3.0).

## Gymnasium, PettingZoo and episode categories

`UFCGymEnv(fighter_a=0, fighter_b=1, side=0, opponent=agent_or_spec, rounds=3,
max_steps=20000, reward_config=...)` exposes one learning agent. Side can be 0 or 1.
`opponent=None` supplies neutral commands. Native/user/SB3 policies all use the same
opponent interface. Reset returns `(vector, info)`; step returns the Gymnasium
five-tuple. Rendering is deliberately absent; record and watch a trace instead.

`UFCParallelEnv` exposes fighter_0 and fighter_1 with simultaneous action submission.
Reset activates both agents; terminal/truncated step results contain both agents,
then `agents` becomes empty. Stepping with an empty action dict after completion
returns five empty dicts. Wrong live-agent keys are rejected.

- **natural**: KO, TKO, SUB, DECISION, or DRAW. `terminated=True`.
- **truncated**: max_steps reached before a result. `truncated=True`; no draw or win.
- **failed**: policy exception, malformed action, native error, or runner I/O/policy
  cleanup failure. The session raises `AgentFailure` for step/policy errors and the
  evaluator records an error row. A failure is never a Gym terminal draw.

The terminal reward is delivered once on the terminating transition. Stepping an
ended MatchSession/Gym episode raises until reset. The result winner -1 before a
finish is not a draw; inspect category/over. `fight_seconds` excludes intros and
breaks; `steps * control_dt` includes them. Profile/mastery bonuses are always zero.

## Rewards

`RewardConfig(version="reward_v1")` defaults to terminal win +1, loss -1, draw 0;
all shaping weights are zero. Optional signed weights multiply per-step changes in
actual damage_dealt, actual damage_taken, knockdowns scored and stamina. Use a
negative damage_taken weight to penalize received damage. Stamina is a raw stamina
change, including recovery. Damage units are HP, not normalized observation units.

The SDK's damage_dealt is the opponent's native damageTaken statistic. This measures
actual HP loss, includes chip, excludes overkill, and is unaffected by round healing.
`calculated_damage_dealt` preserves the legacy damageDealt statistic separately.
No combat statistic implementation or damage rule was changed. Outcomes and win rates
are reported independently of return. Model manifests store the complete reward config.

## Evaluation and reading results

Executed:

```powershell
.venv-sdk/Scripts/ufc-eval.exe run examples/eval_scripted_vs_native.toml --out eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe summarize eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe replay eval_runs/scripted_vs_native/traces/m000000.ufctrace
```

Use a new output directory for each run; existing reports are never overwritten.
The example TOML defines `[agents.name]` with class/kwargs/checkpoint, a seeds list,
rounds, max_steps, side_swap, fighter_swap, record_traces, optional `[reward]`, and
`[[matchups]]` with agent_a, agent_b, fighters_a, fighters_b. Fighter lists accept
indices or roster IDs; `"all"` expands to all eight. `fighters` is a shared shorthand
for both lists. Per-matchup side_swap/fighter_swap override global settings.
Fighter pairs are a Cartesian product. Fighter swapping exchanges agent assignments;
side swapping changes physical sides while each agent retains its assigned fighter.
With overlapping fighter lists the Cartesian product already contains both assignments of every
pair, so `fighter_swap = true` would describe the same gameplay twice.

**Duplicate gameplay (2.2.1).** Every job gets a `gameplay_id`: a hash of what is actually simulated -
per physical side the agent's spec (not its table name), the assigned fighter and the policy seed,
plus the root seed, rounds, max_steps and reward config. Loop indices, pair and match ids are not part
of it. The optional top-level key `duplicates` decides what happens to a repeat:
`"drop"` (default) keeps the first occurrence and lists the rest in `manifest.json` under
`duplicate_gameplay`; `"error"` rejects the configuration with an explanation; `"keep_for_timing"` runs
the repeat but marks it `duplicate_of`, and summaries exclude it from all outcome statistics
(`timing_repeats_excluded`). Different opponents or policy configurations are never merged.
Pair ids name the assignment actually played (`p<matchup>-a<fighter>-b<fighter>-s<seed index>`), so each
pair holds exactly the two side assignments. Match IDs are deterministic `m000000`, numbered after
duplicates are removed (configurations that produced duplicates in 2.2.0 get different numbers now;
`record_traces` refers to the new numbering). Relative checkpoint/manifest paths in
TOML resolve relative to that config file.

Checkpoints enter the gameplay identity through their **content** (SHA-256), not their path (2.2.2): the
same model file moved elsewhere, or the repository checked out somewhere else, keeps every gameplay id.
Agent specs without files have the same ids as in 2.2.1. A checkpoint path that does not exist keeps
its path in the identity (marked `unresolved_path`).

**Plan, stable selectors and starter configs (2.2.2).**

```bash
ufc-eval init --out my_eval.toml        # valid starter configuration, written from the installed package
ufc-eval plan my_eval.toml              # what `run` will execute (same scheduling function)
ufc-eval plan my_eval.toml --json       # machine-readable
```

`plan` lists every match with its current id, its stable `gameplay:<id>` selector, pair id, agents,
fighters, side, seeds and whether its trace will be recorded, plus dropped or timing-only duplicates.
`record_traces` accepts `"none"`, `"all"` or a list mixing current match ids (`"m000012"`) and stable
selectors (`"gameplay:1a2b3c4d"`, a unique prefix of at least 8 hex digits). Gameplay selectors keep
pointing at the same simulation when matchups are added or reordered or duplicates are removed; match ids
do not. Unknown, ambiguous or malformed selectors are errors before anything runs. A selector that
names a gameplay with a timing repeat records the counted (first) row.

**Workers (2.3.0).** `ufc-eval run CONFIG --out DIR --workers N` runs matches in N separate processes
(default 1; at most the number of logical CPUs). The schedule, seeds, ids, pairs and duplicate handling
do not depend on N; rows are written by one writer in schedule order, so `matches.jsonl` differs between
worker counts only in timing fields. See [PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md).

Outputs:

- `manifest.json`: running then complete/interrupted/failed, versions/build/git,
  platform/CPU, full config and original TOML, schedule, effective seeds, schema and
  control dt, agent declarations, privilege flags, checkpoint SHA-256 and counters.
- `matches.jsonl` and `matches.csv`: one row per completed attempt, incrementally
  flushed and fsynced. Rows include agent identities, sides, fighters, seeds,
  natural/truncated/failed category, W/D/L per agent only for natural results,
  finish method, round, fighting seconds, steps, both combat-stat dicts, returns,
  inference count/mean/p95/max in seconds, trace path and error. CSV nested fields
  are JSON strings. JSONL is the authoritative source for summary rebuilding.
- `summary.json` and `summary.md`: overall/by-opponent/by-fighter/by-side W/D/L,
  durations, finish methods, truncations, failures, latency and uncertainty.

Wilson 95% intervals use wins divided by **natural** matches (draws are not wins).
The paired bootstrap resamples complete natural side-swapped pairs, 2,000 resamples
with seed 2022001. Each pair averages A-minus-B scores (win +1, draw 0, loss -1).
Incomplete/truncated/failed pairs are excluded and counted. Pair summaries are also
reported per agent matchup. A four-match sample can give a degenerate bootstrap
interval; this is not evidence of certainty or generalization. Wilson intervals do
not model within-pair dependence; use the paired result alongside the marginal rate.
Pooled latency mean is weighted by inference count; `p95_of_match_p95` is explicitly
a percentile of match percentiles, not a pooled latency percentile.

Ctrl+C marks the manifest interrupted and preserves flushed rows. The interrupted
in-flight match has no completed row; the full schedule identifies remaining work.
A partial final JSONL record can be ignored on summarize, with that fact recorded.
A hard kill/power loss can leave status running; Ctrl+C recovery was exercised by
an injected KeyboardInterrupt test (serial and with 2 workers), not a manual console signal.

Rows also contain `final_a` / `final_b` (health and stamina at the end) since 2.3.0, and summaries add
per-agent combat means (damage dealt/taken, strikes landed/thrown, accuracy, knockdowns, final stamina).

### Sharing results: `ufc-eval export`

`manifest.json` and the `metadata=` line of recorded traces store the paths you used, for example the
absolute path of a checkpoint, which can contain your user name. Make a sharing copy instead of
publishing the run directory:

```bash
ufc-eval export runs/my_run --out share/my_run
```

- The run directory is only read.
- JSON, JSONL, CSV (also JSON inside cells), Markdown, TOML, text and trace headers are rewritten: Windows
  drive paths (also with escaped backslashes, as inside TOML or Python error messages), UNC paths,
  `file:` URIs, absolute POSIX paths with two or more components and `~/` paths are replaced. Paths inside
  the run become `<run>/relative/path`; any other path becomes `<local-path-N>` (consistent within one
  export). Slashes in ordinary text (`W / D / L`, `1/60`, URLs, build ids) are left alone.
- Results, seeds, policy and checkpoint hashes, engine/build provenance, pair and gameplay ids are
  unchanged: `summarize` on the exported rows reproduces the original summary exactly (tested).
- Traces: only header lines are rewritten; the command and state-hash lines are copied byte for byte and
  every exported trace is replay-verified.
- Not copied (listed with the reason): model weights and other binary files, symbolic links (never
  followed), temporary files, unknown formats.
- `export_report.json` lists the SHA-256 of every source and exported file and the number of replacements
  per category; it never contains the original paths. `residual_warnings` flags remaining occurrences of
  your home directory or user name; the export fails (`ok: false`, exit code 1) if there are any.
- Scope: only the path patterns above are recognised. Names, e-mail addresses or host names in free text
  are not detected; review a copy before publishing it.
- A sharing copy is for reading and auditing. It cannot be re-run as is (checkpoint paths are
  placeholders; checkpoints are identified by `checkpoint_sha256`). Re-run experiments from the original
  configuration with the original files.

## Training and frozen policies

Executed CPU run:

```powershell
.venv-sdk/Scripts/python.exe examples/train_ppo.py --timesteps 100000 --seed 0 --out runs/ppo_easy_100k
.venv-sdk/Scripts/ufc-eval.exe replay runs/ppo_easy_100k/evaluation/traces/m000000.ufctrace
```

The script accepts --timesteps, --seed, --fighter-a, --fighter-b, --side,
--opponent (JSON spec or @JSON-file), --reward-config (JSON or @JSON-file),
--eval-seeds, --max-steps, --rollout-steps, --device and --out. Arguments other than the
shown/default run were not all individually exercised. It uses PPO + MLP, one Torch thread,
rollout 500, batch 100, four epochs and learning rate 0.0003. The parallel variant
`examples/train_ppo_parallel.py` (N environments) is described in [PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md).
SB3 may round other budgets up to whole rollouts; actual and requested counts are
both recorded. No claim is made that these are good hyperparameters.

It saves `model.zip` plus `model.manifest.json`, verifies a reload prediction, and
runs the ordinary evaluation code path. `training_report.json` records actual
training timesteps, wall time, episode seeds/categories and evaluation status.
Training uses explicit successive seeds in 0..9999; validation is reserved for
10000..19999; the example held-out test uses 20000 and 20001, each on both sides.
No validation tuning was performed. Do not tune to this test set and still call
it held out. The final partial training episode is not counted as a completed bout.

`SB3PolicyAgent(checkpoint=...)` requires the adjacent `.manifest.json` (or explicit
manifest path), validates observation/action schema versions, spaces and reward
config, freezes weights and uses deterministic inference by default. It resets
state/episode_start and supports a policy reset_recurrent_state hook; an LSTM training
example is not provided. Inference never trains or updates weights.

### Devices: CPU and CUDA (2.2.2)

`SB3PolicyAgent(..., device=...)`, `examples/train_ppo.py --device` and
`examples/train_ppo_parallel.py --device` accept `cpu` (the default), `cuda` (the current CUDA device) and
`cuda:N`. There is no `auto`: requesting CUDA where it is not available raises `DeviceUnavailable` instead
of silently using the CPU, so a benchmark never changes execution path unnoticed. CPU-based tests pass
`device="cpu"` explicitly, so a GPU host runs the same path. Training reports and evaluation manifests
record the device actually used and `torch`, `stable_baselines3`, the CUDA version torch was built for,
cuDNN, `torch.are_deterministic_algorithms_enabled()`, `cudnn.deterministic`, `cudnn.benchmark` and the
thread count (`torch_runtime` in `manifest.json`, `runtime` in `training_report.json`).

Stochastic inference (`deterministic=False`) uses a private RNG state seeded by `reset(seed)`: the CPU
generator and, on CUDA, the generator of the policy's device are saved and restored around each call
(`torch.random.fork_rng`), so the caller's and other agents' global Torch RNG streams are untouched
(tested on the CPU: the global state is unchanged and equal seeds give equal action sequences). Torch's
RNG state is process-global; this isolation holds for sequential use within a thread. Do not run
stochastic policies concurrently in threads of one process; use processes (`--workers`).

Inference latency on CUDA: `predict` copies the action back to the host, which waits for queued GPU work,
so the wall-clock latency measured around `act` includes the GPU time.

Reproducibility: short repeated runs on the same machine, build and device gave identical results in our
tests. That is not a promise of bitwise equality across operating systems, CPU models, GPUs, drivers or
library versions; enabling Torch's deterministic algorithms does not make results identical across
different hardware either. **No CUDA run has been executed** for this release (no NVIDIA GPU was
available); the CUDA code paths are tested only for the error raised when CUDA is unavailable.

Minimum versions: the training tests passed with the oldest allowed combination (torch 2.0.1 CPU,
stable-baselines3 2.4.0, gymnasium 1.0.0, pettingzoo 1.24.0, numpy 1.26.4) on Windows Python 3.11.

## Measured results and reproducibility limits

The matches below were simulated with v2.2.0 (2.2.1 does not change combat; a re-run of 128 reference matches reproduced them exactly) on one Windows 11 x64 machine (CPU only, MSVC 19.44 /
19.50, Python 3.11) unless marked Ubuntu. These are local measurements, not a leaderboard. The native
AI is a **privileged reference opponent** (it reads more than the public observation), so none of
these numbers is an equal-information comparison between algorithms.

### Reference benchmark: scripted agent vs native AI (corrected in 2.2.1)

The v2.2.0 configuration (`fighters_a = fighters_b = [0, 3, 5, 7]` with `fighter_swap = true`) scheduled
**672 executions** but only **384 unique gameplay configurations**: 96 were executed once and 288 twice,
and every duplicate pair produced identical outcomes, durations, steps, statistics and returns. The 672
executions really ran; the error was counting the 288 repeats as additional evidence. 2.2.1 sets
`fighter_swap = false` in `examples/benchmark_reference.toml` (384 unique matches, 96 per opponent) and
the scheduler now removes such repeats.

The corrected figures below are a **derived dataset** from the original v2.2.0 rows - nothing was
re-simulated, and the matches keep their original v2.2.0 engine/build provenance. Each unique
configuration is counted once; 384 unique configurations are not automatically 384 independent
statistical samples (the Wilson intervals treat each retained match as one observation).

| Opponent (native AI) | v2.2.0 report (672 executions) | Corrected (384 unique configurations) | Corrected win rate (Wilson 95 %) |
|---|---|---|---|
| Easy | 148 / 0 / 20 (88.1 %) | **86 / 0 / 10** | **89.58 %** [0.819, 0.942] |
| Normal | 32 / 0 / 136 (19.0 %) | **20 / 0 / 76** | **20.83 %** [0.139, 0.300] |
| Hard | 0 / 0 / 168 | **0 / 0 / 96** | 0 % [0.000, 0.038] |
| Hard, adaptive | 0 / 0 / 168 | **0 / 0 / 96** | 0 % [0.000, 0.038] |

Side-swapped pairs (corrected): 192 complete pairs; mean scripted-minus-native score -0.448, paired
bootstrap 95 % [-0.573, -0.323] (v2.2.0 report: 336 "pairs", -0.464 [-0.560, -0.375]). Finish methods
(corrected): 378 KO, 6 TKO. Per opponent: Easy +0.79 [0.63, 0.96], Normal -0.58 [-0.79, -0.33],
Hard and Hard adaptive -1.00 (48 pairs each).

**Auditing the correction.** The release asset `ufc_env-2.2.1-example-results.zip` contains
`corrected/benchmark_reference/` with `correction.json` (source release, SHA-256 of the source
artifact `ufc_env-2.2.0-example-results.zip` = `c3ecb0c6a26ae8c32f7542ac4d3aea51535bed897745b64218e416bdfc92a8cb`,
the removal rule, 672 original rows, 384 retained, 288 excluded, 0 excluded with differing gameplay, and
the retained/excluded match ids), `matches.jsonl` (retained rows, unchanged apart from `gameplay_id`),
`excluded_duplicates.jsonl` (each excluded row with `duplicate_of` and `identical_gameplay`), the
untouched `source_manifest.json`, and regenerated summaries. The raw v2.2.0 data is included unchanged
under `original/`. To reproduce the correction:

```bash
ufc-eval dedupe original/eval_runs/benchmark_reference --out my_corrected \
  --source-label "UFC-Game v2.2.0 example results" \
  --source-sha256 c3ecb0c6a26ae8c32f7542ac4d3aea51535bed897745b64218e416bdfc92a8cb
```

As an execution check of the corrected scheduler, one seed of the corrected configuration (128 matches)
was re-run with 2.2.1: no duplicates were scheduled and all 128 matches reproduced the corresponding
corrected v2.2.0 rows exactly (same gameplay id, outcome, method, round, duration, steps, statistics and
returns).

The PPO evaluations below did **not** contain duplicate configurations (140 of 140 and 40 of 40 rows are
unique) and are unchanged.

### Example training run: PPO + MLP (Stable-Baselines3)

Command (executed):

```powershell
python examples/train_ppo.py --timesteps 1000000 --seed 7 --out runs/ppo_shaped_1m `
  --eval-seeds 20000,20001,20002,20003,20004,20005,20006,20007,20008,20009,20010,20011,20012,20013,20014,20015,20016,20017,20018,20019 `
  --reward-config '{"damage_dealt": 0.01, "damage_taken": -0.01}'
```

Setup: learner = fighter 0 (side 0) against fighter 1 controlled by the **Easy** native AI; reward
`reward_v1` = terminal win +1 / loss -1 / draw 0 plus 0.01 x (damage dealt - damage taken), where
damage is the HP actually removed (chip damage included, overkill and between-round healing excluded).
PPO defaults of the example (n_steps 500, batch 100, 4 epochs, lr 3e-4), one CPU thread.
1,000,000 timesteps took **2,124.6 s** (35.4 min); 111 training episodes, all natural.

Training-time wins of the stochastic policy (training seeds 0-9999 range, per 20 episodes):
0/20, 3/20, 8/20, 5/20, 13/20, then 10/11 in the last 11 episodes.

Evaluation of the saved and reloaded checkpoint (deterministic actions, frozen weights), held-out
test seeds only:

| Evaluation (agent A = PPO) | Matches | W / D / L | Win rate (Wilson 95 %) | Finish |
|---|---|---|---|---|
| Training pairing vs Easy, seeds 20000-20019, sides swapped | 40 | 40 / 0 / 0 | 1.000 [0.912, 1.000] | all KO |
| Training pairing vs Easy, seeds 20020-20024, sides swapped | 10 | 10 / 0 / 0 | 1.00 [0.72, 1.00] | all KO |
| Training pairing vs **Normal** | 10 | 6 / 0 / 4 | 0.60 [0.31, 0.83] | all KO |
| Training pairing vs **Hard** | 10 | 0 / 0 / 10 | 0.00 [0.00, 0.28] | all KO |
| Training pairing vs the **scripted agent** | 10 | 0 / 0 / 10 | 0.00 [0.00, 0.28] | all decisions |
| Unseen opponent fighters 2-7 vs Easy | 60 | 42 / 0 / 18 | 0.70 [0.57, 0.80] | 50 KO, 10 SUB |
| PPO playing fighters 2, 3, 5, 7 (never trained) vs Easy | 40 | 40 / 0 / 0 | 1.00 [0.91, 1.00] | all KO |

(Second to last rows: `ufc-eval run examples/eval_ppo_generalization.toml`, 140 matches, all natural.)
Against unseen opponent fighters it won 10/10 against fighters 3, 4 and 5, 6/10 against 2 and 7, and
0/10 against fighter 6 (Oliveira, all losses by submission).

Interpretation: the checkpoint performed well against its training opponent on unseen seeds, but
generalization to other opponent policies and some fighter matchups was limited (0/10 against Hard,
0/10 on points against the scripted agent, 0/10 against fighter 6). The run demonstrates the complete
train / save / reload / evaluate workflow; it makes no claim about how well PPO, or any other algorithm,
can do in this environment.
Inference latency of the MLP policy: mean 0.72 ms per action, maximum 58 ms (wall clock, CPU; it never
affects simulated time).

The two example runs differ in several settings at once (reward shaping, timesteps, seeds), so the
difference between them cannot be attributed to any single factor. An earlier 100,000-timestep run with the terminal reward only (`runs/ppo_easy_100k`, 218.8 s) lost all
4 of its held-out matches.

### Automated verification (v2.2.0 release, historical)

These are the checks recorded for the v2.2.0 artifacts. The 2.2.1 checks are listed in
[SDK_VERIFICATION.md](SDK_VERIFICATION.md#v221-release-verification) and in the 2.2.1 release notes.


| Check | Platform | Result |
|---|---|---|
| C++ regression + SDK native tests (`logic_tests`) | Windows MSVC, Ubuntu GCC 13.3 | 40 groups, 562,504 assertions, 0 failures |
| `balance_sim --quick` | Windows | 2,176 simulated bouts, none capped |
| SDK pytest, installed release wheel in a fresh venv, `-m "not train" -W error` | Windows py3.11, py3.13; Ubuntu 24.04 py3.11, py3.12 | 42 passed, 2 deselected, on each of the four |
| SDK pytest incl. SB3 training integration | Windows py3.11, Ubuntu py3.12 | 44 passed on each |
| Replay of a Windows-recorded trace on Linux wheels | Ubuntu py3.11 and py3.12 | 2,512 / 2,512 state hashes matched |
| Replay of a Linux-recorded trace on Windows (wheel and game viewer) | Windows py3.13, game | 2,031 / 2,031 matched; `ufc-watch --wait` exit code 0 |
| Game viewer replay (`--replay --replay-exit`) | Windows | 2,512 / 2,512 steps verified, exit code 0 |

The pytest suite covers: native C++ vs Python stepping with identical commands (a natively generated
2,000-step command/hash fixture), reset reproducibility, explicit seed 0, isolation of independent
environments, simultaneous action submission, side/coordinate conversion, sustained vs edge inputs,
legal buffered attacks vs malformed actions, natural termination vs truncation vs execution failure,
single terminal reward, resetting fixed/adaptive native controllers, Gymnasium `check_env`, PettingZoo
`parallel_api_test`, PPO save / reload / evaluate (64-timestep smoke runs), trace replay verification
and the `ufc-watch` launcher. Pytest cases, C++ assertions, simulated matches and training timesteps
are different units and are reported separately.

### Reproducibility scope

- Tested: identical observation hashes for the same seed and commands within one build; traces
  recorded with the Windows MSVC build replayed with matching hashes on the Ubuntu GCC 13.3 build and
  vice versa; the game's renderer replaying a trace without changing it.
- Not promised: bitwise equality on other compilers, CPU architectures, future engine versions or
  different control frequencies; GPU training reproducibility; identical wall-clock latencies.
- Policies: SB3 inference is deterministic in evaluation (`deterministic=True`); training itself was
  run once and was not re-run to check bitwise reproducibility of the optimisation.
- Observation hashes cover the exposed observation fields, not every hidden simulator field.

## Recording and watching a match

The first-match example above demonstrates Python production of a viewer trace.
Low-level API illustration (the equivalent path is exercised by tests):

```python
from ufc_env import _core

env = _core.FightEnv(0, 1, rounds=3)
env.reset(_core.native_seed_for(0))
env.start_recording("experiment", '{"agent":"custom"}')
env.step(_core.FighterCommand(), _core.FighterCommand())
env.save_trace("match.ufctrace")
```

start_recording starts a fresh match from the current nonzero native seed; call it
before a rollout, not as a mid-fight snapshot. reset clears an active trace and
updates the header. The first recorded step sets dt; later dt changes are rejected
before mutation. stop_recording retains the captured trace. `trace()` returns a
copied header/step snapshot; save_trace writes UTF-8 paths. Use `_core.TracePlayer`
for step_once/done/verified/mismatch_at or `_core.replay_and_verify(path)` for a full
headless check. A mismatch index is zero-based; verified means no mismatch so far,
so also check done when manually stepping.

Trace schema 1 is exactly the contract in `include/ReplayTrace.h`: `UFCTRACE 1`,
ten key=value header lines, `---`, then 16 command fields plus a hexadecimal FNV-1a
observation hash per step, and mandatory `END count`. The header count must agree.
Command floats use nine significant digits and C locale. Labels/metadata are
single-line; JSON metadata is writer-supplied. Fighter IDs are roster indices;
seed is the nonzero native seed. TracePlayer uses the header dt through FightEnv.
There is no graphics/audio dependency in the replay verifier.

### Watching a recorded match in the game

The game (v2.2.0 or newer, from the release zip/tar.gz or built from this repository) has a replay
viewer. It does **not** use the in-game Exhibition AI: it loads the trace, rebuilds the same
`FightEnv` (fighters, rounds, native seed, control dt), and applies the recorded command pair of each
step through `TracePlayer::stepOnce()` — exactly the call sequence the SDK made. After every step it
compares the observation hash with the recorded one; the HUD shows `REPLAY | STEP n / N | VERIFIED`, or
`MISMATCH AT STEP k` (in red) if the trajectory ever diverges, and the replay stops at that step.

Rendering cannot change the trajectory: the viewer advances the simulation only in whole control
steps from an accumulator (real time x playback speed), so frame rate, slow-motion effects and the
playback speed only change *how fast* steps are consumed. Visual effects use their own random
generator, never the combat RNG. Replays never write the player profile, records or playtest log.

Executed (Windows, game built from this commit):

```powershell
.\UFC_Championship.exe --replay runs\first_match.ufctrace --replay-exit --replay-speed 8
# log: REPLAY: finished 2512/2512 steps, verified=1, mismatch_at=-1, over=1   (exit code 0)
```

Options: `--replay-speed X` (control steps per rendered 1/60 s; `Tab` cycles 1x/2x/4x while
watching) and `--replay-exit` (close when finished). `Esc` pauses (resume / restart replay / main menu).

Exit codes of a `--replay` run (since 2.2.1; also returned by `ufc-watch --wait`):

| Code | Meaning |
|---|---|
| 0 | every recorded step was replayed and every state hash matched |
| 2 | the trace could not be loaded (missing, garbled, truncated, unknown schema) |
| 3 | a state hash did not match; the replay stopped at that step |
| 4 | the replay was interrupted before its last step (window closed, main menu, ...) |

The code describes the most recent replay run (restarting or re-watching starts a new run). A game
started without `--replay` keeps its ordinary exit code (0). In 2.2.0, closing the window before the end
also returned 0, so 0 did not guarantee a complete replay; 2.2.1 tracks completion explicitly.

From Python, `ufc-watch` launches the game with those options:

```powershell
ufc-watch runs\first_match.ufctrace --game C:\path\to\UFC_Championship.exe
ufc-watch runs\first_match.ufctrace --game C:\path\to\UFC_Championship.exe --speed 4 --wait   # returns the game's exit code
$env:UFC_GAME = 'C:\path\to\UFC_Championship.exe'; ufc-watch runs\first_match.ufctrace
```

`ufc-eval` records traces for the match ids listed in `record_traces` (or `"all"`); they are written
next to the results (`traces/<match id>.ufctrace`) and can be watched the same way.
`ufc-eval replay TRACE` re-simulates a trace headlessly and prints the verification result.

Note on control frequency: the in-game **Exhibition** mode runs the native AI inside
`Match::update` on every 1/120 s internal substep, while the SDK, `simulateBout` and `ufc-eval`
call controllers once per 1/60 s control step. Exhibition fights are therefore not the benchmark
schedule; replays of SDK traces are.
