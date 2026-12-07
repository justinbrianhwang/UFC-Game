# Robustness and observation perturbations

`PerturbationConfig` (`ufc_env.perturb`, version `perturb_v1`) changes what agents **observe**, never the
simulation: rewards, statistics, outcomes and traces see the clean state. Use it in `MatchSession(...,
perturbation=...)`, the Gymnasium / PettingZoo wrappers, and `perturbation = {...}` in evaluation and
benchmark configurations (then part of the gameplay identity).

| Field | Applies to | Semantics |
|---|---|---|
| `state_noise_std` | numeric observation | Gaussian noise added to every value, then clipped to the field's range |
| `feature_dropout` | numeric | each value is replaced by the missing value 0.0 with this probability per step (0.0 can also be a real value: dropout is not separately flagged) |
| `observation_delay` | numeric | the agent sees the observation from k steps earlier; at reset the delay line is filled with the first observation |
| `observation_interval` | numeric | a new observation every k steps, held in between (reduced observation frequency) |
| `image_noise_std` | each newly sampled frame | Gaussian noise in 0..255 units, rounded and clipped |
| `image_occlusion`, `occlusion_size` | sampled frames | with this probability a grey (128) square covering `occlusion_size` of each side, at a random position |
| `frame_dropout` | sampled frames | with this probability a new frame is lost and the previous one is held |
| `frame_delay` | sampled frames | frames are delivered k samples late; the first frame fills the delay |

Each side has its own random stream derived from the episode root seed (`perturbation_seed(root, side)`),
independent of the environment and policy streams: the same seed gives the same perturbation sequence
(tested), different seeds differ, and one side's perturbation never consumes another's numbers. A zero
configuration is treated as clean and reproduces clean observations bit for bit (tested). Counters
(`dropped_values`, `held_steps`, `dropped_frames`, `occluded_frames`) are kept per side.

Policy latency is not sensor delay: `observation_delay` is simulated; inference time never advances the
simulation. For benchmark comparisons (clean vs perturbed on matched fixtures, absolute and relative change,
paired intervals, failure counts) see [BENCHMARK_PROTOCOL.md](BENCHMARK_PROTOCOL.md).
