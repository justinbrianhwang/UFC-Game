# Model zoo

Every policy implements the agent lifecycle `reset(seed, metadata)`, `act(observation)`, `close()` and can
be used in `MatchSession`, Gymnasium / PettingZoo loops, `ufc-eval` configurations and the local registry
(`ufc-models`). The base SDK needs only NumPy; the learning families need the training extras
(`pip install "ufc-env[train]"`: PyTorch, Stable-Baselines3, sb3-contrib).

## Baselines (no learning library)

| Agent | Class | Information | Notes |
|---|---|---|---|
| No-op | `ufc_env.agents:NoopAgent` | public | controlled minimum |
| Random | `ufc_env.zoo.baselines:RandomAgent` | public | uniform over the declared action space, own seeded stream; `use_mask=True` draws grapple / stance-switch values only among those the public mask marks available (mask-aware, tested: 0 unavailable choices), `False` ignores the mask |
| Rule-based | `ufc_env.zoo.baselines:RuleBasedAgent` | public | documented hand-written strategy (range keeping, combinations, guard on visible startups; advanced: shots, sprawls, clinch control and knees, ground advance / strikes / escapes, submissions when legal) |
| Public adaptive | `ufc_env.zoo.baselines:PublicAdaptiveAgent` | public | rule-based play that counts the opponent's visible attack startups and shots during the match (reset every episode) and shifts its defences; hand-coded adaptation, not learned |
| Native fixed | `ufc_env.agents:NativeAIAgent` | **privileged** | the game AI; reads the engine |
| Native adaptive | `NativeAIAgent(adaptive=True)` | **privileged** | the game AI with its adaptive layer |

Native results are privileged reference results; equal-information comparisons use only public agents.
All baselines are registered built-ins (`random`, `rule-based`, `public-adaptive`, `native-*`).

## Learning families

`ufc-zoo train --family F --out DIR [--timesteps N] [--ruleset advanced|legacy] [--seed S] [--device cpu|cuda[:N]] [--n-envs K]`
and `ufc-zoo smoke --out DIR` (all families). Defaults: advanced ruleset, Makhachev (7) vs McGregor (1), side
0, opponent native AI Easy, one environment, CPU.

| Family | Algorithm | Input | Architecture | Action representation |
|---|---|---|---|---|
| `dqn` | SB3 DQN | state (schema 2) | MLP Q-network, replay buffer 20k, epsilon-greedy, target network | **discrete catalogue** (`ufc_env.zoo.catalogue`: 32 entries under schema 2, 18 under schema 1; published in the manifest with the omitted combinations); masks not consumed |
| `ppo_mlp` | SB3 PPO | state | MLP actor-critic | MultiDiscrete (full action schema) |
| `ppo_lstm` | sb3-contrib RecurrentPPO | state | LSTM actor-critic; hidden state per environment, reset at episode starts, sequence batching by the library | MultiDiscrete |
| `ppo_transformer` | SB3 PPO + `HistoryTransformerExtractor` | last 8 states (explicit stacked history from `HistoryWrapper`, oldest first) | causal Transformer (2 layers, 4 heads, d=64), learned positions, learned padding embedding for steps before the episode start; output = encoding of the newest step | MultiDiscrete |
| `bc` | behaviour cloning (PyTorch) | state | MLP 164-256-256 with one categorical head per action dimension | MultiDiscrete |
| `cnn_ppo` | SB3 PPO, `CnnPolicy` | RGB only (84x84 default) | Nature CNN | MultiDiscrete |
| `vit_ppo` | SB3 PPO + `ViTExtractor` | RGB only | Vision Transformer from random initialisation: 12x12 patches (8x8 when the size is not divisible by 12), CLS token, learned positions, 2 layers, 4 heads, d=64; no pretrained weights | MultiDiscrete |
| `multimodal_ppo` | SB3 PPO, `MultiInputPolicy` | state + RGB of the same step | SB3 `CombinedExtractor`: Nature CNN for the image, flatten for the state, concatenation (fusion), shared MLP heads | MultiDiscrete |

The image families receive no structured state (`rgb` mode). The DQN catalogue differs from the other
families' action space: compare it with them only on the matched-action track (the same catalogue for
both). Interaction budgets equal across families do not mean equal compute (images cost more per step).

Each run writes `model.zip` (or `model.pt`), `model.manifest.json` and `training_report.json`:

- **manifest**: family, algorithm, model version, ruleset, observation mode and schema, action schema,
  catalogue (DQN), mask semantics, visual spec, history window and how it is supplied, reward
  configuration, information access (public), training seed and budget, environments, opponents, fighters,
  side, seed partitions (train 0..9999, test 20000..29999), checkpoint SHA-256 and size, device,
  dependency versions, engine version, status (`smoke example`), parameter counts;
- **report**: actual environment steps (behaviour cloning: training frames), optimiser updates, the L2 norm
  of the parameter change, the last optimiser loss records, the episode seeds used, whether reloaded
  predictions equal the trained model's (deterministic actions on 16 stored observations), wall time, and
  real evaluation matches on held-out seeds through the ordinary agent interface, with the category of each
  match (`natural` or `truncated`; a truncated match is not a result).

`ZooPolicyAgent(checkpoint)` loads any family. In `reset` it refuses a match whose ruleset, observation
schema or observation mode differs from the manifest (before the first action) and checks the image shape.
Recurrent state and transformer history start fresh every episode (tested: the same seed gives the same
actions after other episodes in between). Stochastic inference uses a private generator per episode.

### Behaviour cloning data

Demonstrations come from real matches: teacher = native AI Hard (**privileged**), student = public state
observation of the same side; the dataset (`demonstrations.npz`, `demonstrations.json`) records frames,
trajectory id, step, the teacher's access, seeds and the opponent. Splits are by whole trajectories
(seeded shuffle; no trajectory in two partitions, tested). No images are stored. Offline accuracy is
reported next to the majority-class accuracy and does not establish combat performance.

## Executed smoke run (this build)

`ufc-zoo smoke --timesteps 1024` (Windows, CPU, Python 3.11, torch 2.15.0+cpu, SB3 / sb3-contrib 2.9.2);
raw reports in `release/v2.4.0-work/results/phase4/zoo_smoke_2/` (local).

| Family | Env steps | Optimiser updates | Parameter change (L2) | Reload equal | Train wall | Evaluation (2 matches) |
|---|---|---|---|---|---|---|
| dqn | 1,024 | 192 | 0.79 | yes | 7.8 s | truncated, truncated |
| ppo_mlp | 1,024 | 16 | 0.66 | yes | 5.5 s | natural, natural |
| ppo_lstm | 1,024 | 16 | 1.21 | yes | 15.7 s | truncated, truncated |
| ppo_transformer | 1,024 | 16 | 0.60 | yes | 13.7 s | natural, natural |
| bc | 6,000 frames (4 trajectories) | 192 | 7.63 | yes | 10.6 s | natural, natural |
| cnn_ppo | 1,024 | 32 | 1.08 | yes | 20.1 s | truncated, truncated |
| vit_ppo | 1,024 | 32 | 0.50 | yes | 25.3 s | natural, natural |
| multimodal_ppo | 1,024 | 32 | 1.14 | yes | 23.2 s | truncated, truncated |

Behaviour cloning offline exact-match accuracy: 0.66 on the held-out test trajectory (movement dimension
0.67 vs 0.59 majority); most other dimensions are almost always "none" in these demonstrations, so their
accuracy is close to the majority class.

These runs prove that each family's real learning code runs, updates parameters, saves, reloads and plays
complete matches. With about a thousand interactions **none of these policies is a trained competitor**;
the evaluation categories say nothing about algorithm quality, and no comparison between families should
be drawn from them. Bug found and fixed during this run: the first transformer extractor masked padded
history keys under a causal mask, which produced NaN for fully masked rows; padded steps now use a learned
padding embedding.

### Release-candidate rerun (2.4.0 verification)

The same `ufc-zoo smoke --timesteps 1024` was run again on the final code (Windows, CPU, same versions) while
other verification jobs shared the machine, so wall times are longer and not comparable.

| Family | Optimiser updates | Parameter change (L2) | Reload equal | Train wall | Evaluation (2 matches) |
|---|---|---|---|---|---|
| dqn | 192 | 0.79 | yes | 12.6 s | truncated, truncated |
| ppo_mlp | 16 | 0.66 | yes | 11.9 s | natural, natural |
| ppo_lstm | 16 | 1.21 | yes | 28.2 s | truncated, truncated |
| ppo_transformer | 16 | 0.60 | yes | 20.3 s | natural, natural |
| bc | 192 | 7.63 | yes | 258.8 s | natural, natural |
| cnn_ppo | 32 | 1.01 | yes | 57.2 s | truncated, natural |
| vit_ppo | 32 | 0.59 | yes | 41.2 s | natural, natural |
| multimodal_ppo | 32 | 1.18 | yes | 31.5 s | natural, natural |

The state-observation families (dqn, ppo_mlp, ppo_lstm, ppo_transformer, bc) reproduced the parameter
changes of the first run above; the three image families did not (for example cnn_ppo 1.08 then, 1.01 now).
The release-candidate report attributed this to non-deterministic training kernels. A later investigation
(below) showed that this was wrong: the two runs trained on different pixels.

### Training reproducibility with image inputs

Investigated after the release candidate, on the same laptop (Windows, i5-1235U, torch 2.15.0+cpu,
Stable-Baselines3 2.9.2, `n_envs=1`), by hashing the initial parameters, every training observation, every
rollout and the final parameters of `cnn_ppo`, `vit_ppo` and `multimodal_ppo` in separate processes:

- **Repeated runs are bit-identical** when three inputs are the same: the `ufc_env` build, the art the CPU
  rasterizer draws, and the PyTorch CPU thread count. This held for 24 paired runs (3 families x 1 or 10
  threads x deterministic algorithms on or off), with 10 busy processes loading the CPU, with a different
  family order in one process, and for full `ufc-zoo smoke --timesteps 1024` runs.
- **Art source.** Without an explicit `assets_dir`, the renderer uses `UFC_ASSETS_DIR`, a repository checkout
  or `./assets` in the *current working directory* ([VISUAL_OBSERVATIONS.md](VISUAL_OBSERVATIONS.md#assets)).
  The rerun above was started in the repository root (painted sprites); other runs started elsewhere drew
  the procedural fallback art. Different pixels give a different trained model (cnn_ppo L2 1.01 with the
  sprites, 1.47 without). The model manifest records the *configured* `assets_dir` (`null` in both cases),
  not the art that was found, so the two runs looked identical on paper.
- **Renderer build.** The first run used the build of commit `c9e4a36`; the fight-night presentation added
  later (`455ac39`) changed how the scene, and therefore the sprites, is drawn in some positions.
- **Both earlier results were reproduced bit for bit**: the final 2.4.0 wheel with the game's `assets/`
  gives exactly the rerun (cnn_ppo L2 1.010956..., vit_ppo 0.589605..., multimodal_ppo 1.181356..., same
  evaluation matches), and a build of `c9e4a36` with the same assets gives exactly the first run (cnn_ppo
  1.084150...).
- **Thread count.** 1 and 10 PyTorch threads give different initial parameters and therefore different
  models (each reproducible). `torch.use_deterministic_algorithms(True)` changed nothing on the CPU.
- **Seeds are already independent and fixed**: SB3 seeds Python, NumPy and PyTorch from the training seed;
  each training environment draws its episode seeds from its own generator (`seed * 1000 + rank`); the
  native AI opponent is seeded by the episode seed; the observation stream hash was identical across thread
  counts and deterministic settings.

Settings for a repeatable image-input training run (verified only as described above):

```bash
export UFC_ASSETS_DIR=/path/to/UFC_Championship/assets   # or VisualConfig(assets_dir=...); never rely on the cwd
python -c "import torch; torch.set_num_threads(4); from ufc_env.zoo.train import main; main(['train', '--family', 'cnn_ppo', '--out', 'runs/cnn', '--timesteps', '1024'])"
```

This exact command (`--timesteps 1024`, final Windows wheel, started twice from a folder without `assets/`)
produced byte-identical policy weights and identical evaluation matches. Keep the `ufc_env` build, the
PyTorch / Stable-Baselines3 versions, `--seed`, `--n-envs` and the thread count fixed, and record them with
the run. Not verified: other machines, CPU models or operating systems,
`n_envs > 1`, GPUs, other library versions. Model training is therefore reproducible here *within* one
configuration; the simulation itself is deterministic independently of all of this (rendering never
changes the match; cross-interface check in
[SDK_VERIFICATION.md](SDK_VERIFICATION.md#v240-release-candidate-verification)).

Inference latency per decision, measured with `tools/zoo_latency.py` (one process per family, the checkpoint
above playing 600 advanced-rules steps against the native AI Easy, Windows, i5-1235U, torch 2.15.0+cpu with
10 threads):

| Family | Observation | Parameters | Checkpoint | Act median / p95 (ms) | Loop steps/s | Resident memory after load |
|---|---|---|---|---|---|---|
| dqn | state | 33,600 | 0.3 MB | 0.14 / 0.31 | 2,277 | 286 MB |
| ppo_mlp | state | 32,040 | 0.4 MB | 0.57 / 0.97 | 1,024 | 289 MB |
| bc | state | 118,055 | 0.5 MB | 0.71 / 1.76 | 640 | 207 MB |
| ppo_lstm | state | 908,072 | 10.9 MB | 2.56 / 3.93 | 290 | 304 MB |
| ppo_transformer | state | 113,960 | 1.5 MB | 2.96 / 4.77 | 256 | 290 MB |
| cnn_ppo | rgb | 1,702,600 | 20.6 MB | 3.48 / 5.54 | 140 | 336 MB |
| multimodal_ppo | multimodal | 943,816 | 11.5 MB | 3.34 / 5.47 | 146 | 309 MB |
| vit_ppo | rgb | 133,800 | 1.8 MB | 4.05 / 6.07 | 126 | 292 MB |

"Loop steps/s" includes the simulation, the CPU rendering of the image observations (mean 1.4 - 1.7 ms
per frame) and the policy. About 195 MB of the resident memory is the Python process with torch imported.
Single runs; not a benchmark of the algorithms.

## Self-play

The learner / frozen-opponent interface and population tools are in [SELF_PLAY.md](SELF_PLAY.md).
