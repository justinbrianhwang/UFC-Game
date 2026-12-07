# Self-play

`ufc-selfplay train --out DIR [--timesteps N] [--refresh R] [--pool-size K] [--sampling uniform|recent|pfsp] [--max-steps S] [--seed X]`
(`ufc_env.selfplay`, needs the training extras).

## How it works

- **Learner**: one PPO policy (SB3, state observations, the advanced ruleset by default). Its environments
  cover several matchups `(fighter_a, fighter_b, learner side)`; the default `(7, 1, 0)` and `(1, 7, 1)`
  swap fighters and physical sides. Training episode seeds come from the training partition (0..9999).
- **Population** (`PolicyPopulation`): fixed baselines (default: the public rule-based agent) plus learner
  snapshots. Bootstrap: the randomly initialised learner is snapshot 0, so the pool is never empty. A
  snapshot is taken every `refresh` learner steps; it is a copy inside `DIR/population`, identified by the
  SHA-256 of its checkpoint. At most `pool-size` snapshots are kept: the oldest is dropped and only its copy
  inside the population folder is deleted (never the learner's own files or anything outside the folder).
- **Opponents** (`PoolOpponentAgent`): at every episode start each environment samples one member and keeps
  it for the whole episode; the choice, seed, side and fighters are logged. A new snapshot takes effect at
  each environment's next episode start. Opponents are frozen `ZooPolicyAgent`s loaded from the immutable
  copies (no gradients); their files are hashed when added and again after training
  (`opponent_checkpoints_unchanged`). Recurrent state, history and stochastic RNG are per agent and reset
  every episode; the learner's and the opponents' random streams are separate.
- **Sampling**: `uniform`; `recent` (weight 2^index, newer members more likely); `pfsp` (prioritised
  fictitious self-play: weight (1 - p)^2 with p the learner's observed win rate against the member, Beta(1, 1)
  prior; only natural results count). These are opponent-sampling rules, not full population-based training.
- **Afterwards**: a frozen held-out evaluation as a round-robin league ([AI_LEAGUE.md](AI_LEAGUE.md)) between
  the final learner, the oldest kept snapshot and held-out opponents (native AI Easy - privileged - and the
  public adaptive agent), on held-out seeds 20000, 20001 with a longer step budget.

## Executed example (this build)

`ufc-selfplay train --timesteps 6144 --refresh 1024 --pool-size 3 --sampling pfsp --max-steps 400`
(Windows, CPU; report `release/v2.4.0-work/results/phase5/selfplay_3/selfplay_report.json`, local):

- 7 snapshots created (step 0, every 1,024 steps, final); 4 dropped by the size bound; 16 training episodes;
- opponents sampled: the rule-based baseline and four different learner snapshots, three of them created
  during training; all kept opponent checkpoints unchanged after training;
- league (24 natural bouts, 0 truncated): native Easy 10-0-2 (W-D-L), final learner 4-4-4, public
  adaptive 4-0-8, oldest kept snapshot 2-4-6; Elo 1074 / 1005 / 962 / 958; no cycle candidates.

With 6,144 interactions this demonstrates the machinery only. It says nothing about whether self-play
solves the opponent-specialisation limitation seen with PPO in earlier versions; that needs much larger,
repeated training runs that were not performed.

## Tests

`python/tests/test_v240_selfplay.py`: sampling rules and determinism, PFSP preference, snapshot retention
deleting only its own copies, one fixed opponent per episode with a log, and (marker `train`) a self-play
smoke run that creates at least three snapshots, samples at least two snapshots and leaves every opponent
file unchanged.
