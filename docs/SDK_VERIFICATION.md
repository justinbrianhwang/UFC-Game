# SDK verification record

This record separates test cases, C++ checks, simulation bouts, training timesteps,
and replay steps. Commands were executed in the repository on Windows x64 with the
prepared `.venv-sdk`; no network access was used. Viewer source changes visible in
the shared working tree belong to the parallel front-end work, not this SDK task.

## v2.2.0 (historical)

The sections below, down to "Release verification (v2.2.0 artifacts)", are the v2.2.0 record and are
kept unchanged. Its reference-benchmark figures were corrected in 2.2.1 (see the next major section).

## Milestone status

| Milestone | Status | Principal files | Evidence |
| --- | --- | --- | --- |
| 1. Native layer | Done | include/Version.h, include/FightEnv.h, src/FightEnv.cpp, src/ReplayTrace.cpp, include/NativeController.h, src/NativeController.cpp, CMakeLists.txt, tests/logic_tests.cpp | MSVC Release; 40 groups, 562,504 checks, 0 failures; balance quick passed |
| 2. Python SDK | Done | pyproject.toml, python/src/bindings.cpp, python/ufc_env/{schema,actions,core,rewards,gym_env,pettingzoo_env}.py | Editable build, source archive, wheel from source archive, regular wheel installation; native/Python hash equality, Gym/PettingZoo checks |
| 3. Agents | Done | python/ufc_env/agents.py, python/tests/test_agents.py | Fixed/adaptive reset tests, loader and exception tests, 64-step PPO save/reload/frozen policy test |
| 4. Evaluation | Done | python/ufc_env/evaluation.py, examples/eval_scripted_vs_native.toml, python/tests/test_evaluation.py | Four natural example bouts, summary rebuild, verified replay, scheduling/failure/interruption tests |
| 5. Training | Done | examples/train_ppo.py, runs/ppo_easy_100k/{model.zip,model.manifest.json,training_report.json,evaluation/} | 100,000 actual timesteps, 218.796 s training, 13 completed natural training bouts plus one partial episode; reload checked; four held-out evaluation bouts |
| 6. Tests/docs | Done | python/tests/, docs/SDK.md, docs/RESEARCH.md, CHANGELOG.md, python/ufc_env/watch.py, examples/{first_match,custom_agent}.py | Installed-wheel pytest: 43 passed, 0 failed, 0 skipped in 18.50 s; optional-training exclusion: 41 passed, 2 deselected in 4.29 s; mocked launcher test; standalone custom-agent match |

The final native count includes exact command float round trips, native replay,
corruption index detection, non-ASCII paths, truncated parsing, isolated environments,
seed 0 mapping, native/adaptive resets and preservation of FightEnv move construction.
The original test suite remains included in that count. Earlier development failures
were corrected; the table records the final successful checks.

## Exact build and test commands

```powershell
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' -S . -B build-core -G 'Visual Studio 17 2022' -A x64 -DUFC_BUILD_GAME=OFF
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' --build build-core --config Release
build-core/Release/logic_tests.exe
build-core/Release/balance_sim.exe --quick
# Incremental native rerun after the final test/API changes:
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' --build build-core --config Release --target logic_tests
build-core/Release/logic_tests.exe

$env:CMAKE_GENERATOR='Visual Studio 17 2022'
$env:CMAKE_GENERATOR_PLATFORM='x64'
$env:PATH='C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin;' + $env:PATH
.venv-sdk/Scripts/python.exe -m pip install --no-build-isolation --no-deps -e .
.venv-sdk/Scripts/python.exe -m build --no-isolation
.venv-sdk/Scripts/python.exe -m build --no-isolation --wheel
.venv-sdk/Scripts/python.exe -m pip install --no-deps --force-reinstall dist/ufc_env-2.2.0-cp311-cp311-win_amd64.whl
.venv-sdk/Scripts/python.exe -m build --sdist --no-isolation
.venv-sdk/Scripts/python.exe -m pytest python/tests -q
.venv-sdk/Scripts/python.exe -m pytest python/tests -q -m 'not train'
git diff --check -- CMakeLists.txt README.md docs/RESEARCH.md include/FightEnv.h src/FightEnv.cpp tests/logic_tests.cpp
```

The editable build needed a local ASCII-escaped `.pth` path workaround for Python
3.11's CP949 decoder. The final regular-wheel installation does not need it. Tests
use `build-sdk/pytest-tmp` because the existing external pytest temp directory was
not writable in this sandbox. The source-wheel build emitted MSVC MSB8029 warnings
about incremental builds in a temporary directory; compilation and wheel creation
succeeded. No raylib, graphical or audio components were built.

The clean archive-to-wheel build was followed by an incremental wheel build to
preserve FightEnv's pre-existing move operations and expose copied trace snapshots.
Both final source and wheel artifacts include these changes. Source contents were
inspected for required fighter headers and absence of forbidden asset/build trees.
The native trace fixture is MSVC-specific evidence; on another compiler/platform,
regenerate it with the native logic tests before comparing cross-language hashes.

Artifact inspection found 89 source-archive files and 18 wheel members. The installed
package was confirmed to load from site-packages rather than the source checkout.
LICENSE and NOTICE are included in the wheel. No new source/doc/example file contains
Hangul characters; Unicode test paths use escapes.

SHA-256:

- `dist/ufc_env-2.2.0.tar.gz`: `bed60dedb47b472271e5a84552dacca5c66fcb62f25163981bb970ef40195c30`
- `dist/ufc_env-2.2.0-cp311-cp311-win_amd64.whl`: `4d104bb3fdae4ccfd3e380544147abac6fd7618eac900346cb650f5eee6df538`

## Executed evaluations, training and examples

```powershell
.venv-sdk/Scripts/ufc-eval.exe run examples/eval_scripted_vs_native.toml --out eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe summarize eval_runs/scripted_vs_native
.venv-sdk/Scripts/ufc-eval.exe replay eval_runs/scripted_vs_native/traces/m000000.ufctrace
.venv-sdk/Scripts/python.exe examples/train_ppo.py --timesteps 100000 --seed 0 --out runs/ppo_easy_100k
.venv-sdk/Scripts/ufc-eval.exe replay runs/ppo_easy_100k/evaluation/traces/m000000.ufctrace
.venv-sdk/Scripts/python.exe examples/first_match.py
.venv-sdk/Scripts/ufc-eval.exe replay runs/first_match.ufctrace
```

- `balance_sim --quick`: **2,176** bouts across its experiment loops, all uncapped.
  Breakdown: 224 equal-Hard roster, 256 difficulty mirrors, 64 corner mirrors,
  64 scripted-human, 256 equal-difficulty telemetry, 256 defensive-survivor,
  224 adaptive roster, 448 adaptive-vs-fixed, and 384 habit-probe bouts.
- Scripted-vs-Easy example: **4 natural bouts**, all KO, scripted W/D/L **4/0/0**,
  zero truncations/failures; Wilson win interval **[0.5101, 1.0000]**.
  Two complete side-swapped pairs; A-minus-B +1, bootstrap interval [+1,+1].
- Main PPO run: **100,000 timesteps**, **218.795997 seconds** of training,
  **13 completed natural training bouts**. Used episode seeds 0 through 13;
  the fourteenth episode was partial at the training budget boundary.
- Reloaded PPO evaluation: **4 natural bouts**, all KO, PPO W/D/L **0/0/4**,
  zero truncations/failures; Wilson win interval **[0.0000, 0.4899]**.
  Two complete pairs; A-minus-B -1, bootstrap interval [-1,-1]. Mean fight
  duration 103.3371 simulated seconds; terminal-only mean return -1.
- Standalone custom-agent example: **1 natural bout**, native side 1 won by KO
  in round 1, 39.86794 fighting seconds, 2,512 control steps.
- The full pytest suite's two optional training tests use **64 timesteps each**:
  **128 per full suite invocation**, separate from the main 100,000-timestep run.
  Repeated development test invocations are not combined into a training benchmark.
  Summary-statistics tests use explicitly synthetic result rows; these are not bouts.
- Replay checks apply already-recorded commands, not new independent match samples:
  native fixture **2,000** steps; scripted trace **830**; PPO evaluation trace
  **6,865**; first-match trace **2,512**. All checked hashes matched.

Runtime versions: Python 3.11.6; NumPy 2.4.6; Gymnasium 1.4.0; PettingZoo 1.28.0;
pytest 9.2.0; PyTorch 2.15.0+cpu; Stable-Baselines3 2.9.2; pybind11 3.1.0;
scikit-build-core 1.1.2. Build ID for the measured runs and final installed wheel:
`MSVC-1944/Windows/3934288-dirty`.

## Limits and viewer handoff

Ubuntu, GPU training, cross-platform bitwise replay, a second full optimization run,
and the actual graphical viewer were not tested. Ctrl+C handling was tested through
an injected KeyboardInterrupt, and the launcher was tested with a mocked subprocess.
The sample policy is weak; four held-out matches on one fighter pairing are not a
claim about general playing strength. The small bootstrap intervals can degenerate.

`include/ReplayTrace.h` is unchanged. Trace schema 1 uses ten header fields, two
8-field commands per step, a hexadecimal observation hash, and mandatory END/count.
C-locale floats have nine significant digits, UTF-8 paths are supported, and the
mismatch step is zero-based. Hashes include individual observation fields, no struct
padding. startRecording restarts from the current explicit nonzero seed; it is not
mid-fight capture. Variable recorded dt is rejected because the contract has one dt.

To produce a viewer-ready trace from Python, run `examples/first_match.py`, or call
`env.reset(native_seed_for(seed))`, `env.start_recording(...)`, synchronous step calls,
then `env.save_trace(path)`. Claude's viewer can use TracePlayer::stepOnce unchanged.
`ufc-watch TRACE --game PATH_TO_EXE` passes `--replay` and honors UFC_GAME. Front-end
files and the pre-existing build/ and build-linux/ directories were not edited here.

## Release verification (v2.2.0 artifacts)

Performed after the SDK milestones above, on the release commit `a601baf` (the wheels report
`build_id` `.../v2.2.0-a601baf`; later commits only changed documentation).

| Step | Environment | Result |
| --- | --- | --- |
| sdist build (`python -m build --sdist`), 90 files, no assets/PDF/non-English names | Windows, Python 3.11 | ok |
| Wheels built from that sdist (`pip wheel --no-deps sdist`) | Windows py3.11, py3.13; Ubuntu 24.04 py3.11, py3.12 (GCC 13.3) | 4 wheels |
| Fresh venv + `pip install <wheel> pytest`, tests copied outside the checkout, `pytest -m "not train" -W error` | each of the 4 | 42 passed, 2 deselected |
| Full suite incl. SB3 training integration | Windows py3.11, Ubuntu py3.12 | 44 passed |
| `ufc-eval replay` of a Windows-recorded trace | Ubuntu py3.11, py3.12 | 2,512/2,512 hashes verified |
| `ufc-eval replay` + game viewer (`ufc-watch --wait`) of a Linux-recorded trace | Windows py3.13 + game | 2,031/2,031 verified, exit code 0 |
| Game viewer `--replay --replay-exit` | Windows | 2,512/2,512 steps verified, exit code 0 |
| C++ `logic_tests` | Windows MSVC (game build) | 40 groups, 562,504 checks, 0 failures |
| Reference benchmark `examples/benchmark_reference.toml` | Windows py3.11 | 672 matches, all natural |
| PPO 1,000,000 timesteps + held-out evaluation, generalization config | Windows py3.11, CPU | see docs/SDK.md (40/40 vs Easy in the training pairing; 0/10 vs Hard and vs the scripted agent) |

Fixed during release verification: Windows `os.replace` PermissionError on result files (retry),
viewer start-up while the menu fade was running, a C++ test writing a fixture into the working
directory, and the pytest suite now registers its marker in `conftest.py` so it runs outside the
repository. `ufc-watch` gained `--speed`, `--exit-when-done` and `--wait`.


## Development verification after v2.2.1

This work is versioned `2.2.2.dev0`; no v2.2.0/v2.2.1 tags or published files were replaced.
The observation, action and reward schemas, explicit seed mapping and combat rules are unchanged.

### Changes and regression coverage

| Change | Check |
| --- | --- |
| PettingZoo episode seeding | Equal seeded reset sequences, advancing unseeded resets, explicit zero, reseeding, entropy initialization, action-space independence and separate environments |
| Stable trace selection and installed-only setup | `init` and `plan`, selectors that survive match renumbering, exact recorded match selection and unknown-selector rejection |
| Sharing export | Windows/POSIX/UNC/Unicode paths, original bytes unchanged, numeric result preservation, trace-body preservation and verified replay, no weights/external traces, malformed input and atomic-output failure |
| Editable installation | ASCII/CP949/CP1252 `.pth` decoding, executable import semantics, RECORD hash/size updates and idempotence |
| CPU/CUDA selection | CPU train/save/reload/evaluate, runtime metadata, missing CUDA failure without fallback, per-agent stochastic RNG isolation and restoration on error |

### Local execution

Linux x86_64, glibc 2.41, GCC 14.2.0 and Python 3.12.16 were used for the new local build.
`python -m build` created the sdist and then compiled the regular wheel from that sdist, with
scikit-build-core 1.1.2 and pybind11 3.1.0. The wheel was installed into a separate virtual environment.

| Check | Result |
| --- | --- |
| Native `logic_tests`, fresh build | 41 groups, 562,520 checks, zero failures |
| New seeding/export/selection/packaging regressions against the new installed wheel | 41 passed within the full suite, warnings treated as errors |
| Full non-training SDK suite copied outside the checkout, installed wheel, warnings as errors | 100 passed, 14 training tests deselected |
| Full SDK suite including CPU training, installed wheel, warnings as errors | 112 passed, 2 CUDA tests skipped because hardware is unavailable |
| Unicode-path editable install from an extracted sdist, new interpreter outside checkout, UTF-8 mode off | Import, simulation step and `.pth` decoding passed on Linux |
| Installed-only CLI: init, plan, two complete matches, export, replay both shared traces | Both matches ended naturally; each exported trace verified all 816 steps |

The full training check used Torch 2.15.0+cpu and Stable-Baselines3 2.9.2. External pytest-plugin
autoloading was disabled to keep unrelated environment plugins out of the suite. Actual
`--device cuda` execution on this CPU host failed with a clear unavailable-device error and did not
train on CPU as a fallback.

### Platform automation

`.github/workflows/sdk.yml` builds one sdist and uses cibuildwheel to build CPython 3.11/3.12/3.13
wheels for Windows x64, manylinux_2_28 x86_64, macOS Intel and macOS ARM64. Each platform generates
a native fixture with its own compiler and tests the installed wheel outside the checkout. The
separate Windows 3.11 job runs a real Unicode-path editable installation with `PYTHONUTF8=0`.

`.github/workflows/replay-linux.yml` builds the graphical game on Ubuntu 24.04 and runs it under
Xvfb. `tools/check_replay_linux.py` checks exit 0 for a verified replay, 3 for a changed state hash,
2 for invalid input, 4 for interruption via a normal X11 `WM_DELETE_WINDOW` request, and 0 for
an ordinary game closed the same way. Forced termination is used only for failed-test cleanup.

The first [Linux graphical process run](https://github.com/justinbrianhwang/UFC-Game/actions/runs/47674030241)
passed all five cases: verified 0, mismatch 3, load failure 2, interrupted 4 and ordinary exit 0.
The first SDK matrix run exposed additional portability defects before the Python 3.12/3.13 builds:

- libc++ rejected valid subnormal movements during float extraction. Trace parsing now reads the
  decimal in double precision and rounds into the float range, including the writer's decimal for
  FLT_MAX. Positive/negative subnormals and maxima round-trip; out-of-range inputs remain rejected.
- Compiler descriptions ending in parentheses were mistaken for local paths by the sharing
  exporter. GCC Red Hat, AppleClang and MSVC provenance now have explicit regression coverage.
- Windows test paths mixed short/long aliases or backslashes/POSIX separators. The verification
  helpers now compare canonical paths and use portable manifest keys.
- One reward assertion compared a value after floating-point subtraction with exact equality.
  It still requires exactly one terminal reward, with a tight absolute tolerance of 1e-12 for that
  arithmetic check. Combat and reward calculations were not changed.

The full local results above include these fixes. The initial failed matrix is retained as evidence
of the portability problems; it is not the successful twelve-wheel verification below.

### Completed platform run

Code commit `d0b961fb81d032167a560f657d11da4b39cce509` passed the complete
[SDK workflow](https://github.com/justinbrianhwang/UFC-Game/actions/runs/47674869111).
All twelve wheels were built from the same sdist and tested after installation outside the source
checkout. The run contains the sdist and four platform-specific wheel artifact bundles.

| Platform | Python | Installed-wheel pytest, each ABI | Native checks, each ABI |
| --- | --- | --- | --- |
| Windows x64 | 3.11, 3.12, 3.13 | 100 passed, 13 training tests deselected | 562,520 checks, zero failures |
| manylinux_2_28 x86_64 | 3.11, 3.12, 3.13 | 100 passed, 13 training tests deselected | 562,520 checks, zero failures |
| macOS Intel | 3.11, 3.12, 3.13 | 100 passed, 13 training tests deselected | 561,632 checks, zero failures |
| macOS ARM64 | 3.11, 3.12, 3.13 | 100 passed, 13 training tests deselected | 561,632 checks, zero failures |

Native totals include looped simulation assertions; they are not counts of independent test cases.
Linux wheels have both `manylinux_2_27_x86_64` and `manylinux_2_28_x86_64` tags after auditwheel repair.
Final macOS wheel tags are `macosx_11_0_x86_64` and `macosx_11_0_arm64`.

The Windows Python 3.11 Unicode editable job also passed: UTF-8 mode disabled, system locale cp1252,
ASCII/CP949/CP1252 `.pth` decoding, import from outside the checkout and a real simulation step.
This is not a claim that the Windows system locale itself was changed to CP949.

The same code commit's [Linux graphical replay workflow](https://github.com/justinbrianhwang/UFC-Game/actions/runs/47674869118)
passed all five actual-process cases again, including a normal window-close interruption returning 4.
Later documentation-only changes record these completed runs without changing the tested code.

CI execution results are recorded separately from the workflow configuration. In particular, a
macOS wheel test is not a Windows-to-ARM64 bitwise replay equivalence claim, and a skipped CUDA test
is not a successful GPU check. This environment has no CUDA device; actual CUDA training and
inference remain unexecuted locally. No manual keyboard/gamepad playtest is required by these checks.

## v2.2.1 release verification

Release commit `e72d26c`; every SDK wheel reports `build_id` `.../v2.2.1-e72d26c`. Kinds of checks are
labelled: **unit** (pytest / C++ test functions), **mocked** (subprocess replaced), **execution**
(real simulation or real game process).

### Fixes and their checks

| Fix | Check | Kind | Result |
| --- | --- | --- | --- |
| 1 Duplicate gameplay | `test_v221_fixes.py`: overlapping lists + fighter_swap, identical-fighter matchups, non-overlapping lists, policy-seed identity across sides, pair grouping, different opponents not merged, `duplicates` = error / keep_for_timing, reference schedule = 384 unique (v2.2.0 setting = 672 with 288 repeats), `deduplicate_results` | unit | passed |
| 1 | Independent re-analysis of the published v2.2.0 artifact (SHA-256 `c3ecb0c6...a8cb` verified): 672 rows, 384 unique, 96 x1 and 288 x2, 0 duplicate groups with differing gameplay | execution (data) | confirmed |
| 1 | `ufc-eval dedupe` on that artifact: Easy 86/96, Normal 20/96, Hard 0/96, Hard adaptive 0/96 | execution (data) | matches the expected corrected counts |
| 1 | Corrected configuration, seed 20000 only, run with the release wheel: 128 matches scheduled, 0 duplicates, 128/128 identical to the corrected v2.2.0 rows | execution | passed |
| 1 | PPO evaluations in the v2.2.0 artifact checked for duplicates: 140/140 and 40/40 unique | execution (data) | unaffected |
| 2 Gym automatic reset | `test_v221_fixes.py`: equal seeds -> equal multi-episode sequences, different seeds differ, explicit reseed reproduces, seed 0, automatic resets advance, explicit seeds unchanged, unseeded start uses entropy | unit | passed |
| 2 | Release-check script in every fresh environment: sequence for seed 123 identical on Windows and Ubuntu (`123, 12587170189557361101, 992822559630912803, ...`) | execution | passed |
| 3 Replay exit status | `logic_tests` group "replay exit status": verified, mismatch, load failure, interrupted (incl. restart), ordinary pass-through, real TracePlayer runs | unit (C++) | passed |
| 3 | Game process (`UFC_Championship.exe` from the v2.2.1 Windows zip, fresh extraction): full replay `--replay-exit` -> 0; corrupted hash -> 3; garbage file -> 2; window closed with a normal close request (`CloseMainWindow`, not a kill) 6 s into a replay -> 4; ordinary game closed -> 0 | execution (graphical, Windows) | passed |
| 3 | `ufc-watch --wait` returns the game's code (help text documents 0/2/3/4) | mocked | passed |

### Test counts (actual)

| Suite | Environment | Result |
| --- | --- | --- |
| C++ `logic_tests` | Windows MSVC (game build) | 41 groups, 562,520 assertions, 0 failures |
| `balance_sim --quick` | Windows | completed, no capped bouts |
| SDK pytest `-m "not train" -W error`, release wheel in a fresh venv, tests copied outside the checkout | Windows py3.11, py3.13; Ubuntu 24.04 py3.11, py3.12 | 57 passed, 2 deselected, on each |
| SDK pytest full suite incl. SB3 | Windows py3.11, Ubuntu py3.12 | 59 passed on each |

### Compatibility checks (execution, every fresh environment)

- `examples/first_match.py`: same result as v2.2.0 (natural, side 1 KO, 2,512 steps).
- All 5 traces in the v2.2.0 example-results artifact replay with 2.2.1 and verify.
- Explicit seed 0: two runs identical.
- v2.2.0 PPO checkpoint (`runs/ppo_shaped_1m/model.zip`) loads with 2.2.1 and reproduces 6/6 of its
  v2.2.0 evaluation matches exactly (Windows py3.11 and Ubuntu py3.12 with SB3).

### Game packages (execution)

- Windows zip (fresh extraction): replay exit codes as listed above.
- Ubuntu tar.gz (fresh extraction, WSLg on Ubuntu 24.04): `./run.sh --build-only` built the game;
  `./run.sh --replay <Windows-recorded trace> --replay-exit` started without rebuilding and finished
  2,512/2,512 steps verified, exit code 0. Window-close interruption was exercised on Windows only.
