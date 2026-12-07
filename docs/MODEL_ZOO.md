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

## Self-play

The learner / frozen-opponent interface and population tools are in [SELF_PLAY.md](SELF_PLAY.md).
