"""PettingZoo simultaneous-action ParallelEnv adapter."""
from __future__ import annotations
from copy import deepcopy
from gymnasium.utils import seeding
import numpy as np
from pettingzoo import ParallelEnv
from .core import MatchSession
from .schema import action_space, observation_space, schema_for_ruleset
from .gym_env import observation_space_for, observation_value

class UFCParallelEnv(ParallelEnv):
    metadata = {"name": "ufc_v1", "render_modes": [], "is_parallelizable": True}
    possible_agents = ["fighter_0", "fighter_1"]

    def __init__(self, fighter_a=0, fighter_b=1, rounds=3, max_steps=20000, reward_config=None, render_mode=None,
                 ruleset="legacy", observation_mode="state", visual_config=None, perturbation=None):
        if render_mode is not None: raise ValueError("Watch recorded traces with ufc-watch")
        self.render_mode = render_mode
        self.session = MatchSession(fighter_a, fighter_b, rounds, max_steps=max_steps, reward_config=reward_config,
                                    ruleset=ruleset, observation_mode=observation_mode, visual_config=visual_config,
                                    perturbation=perturbation)
        schema = schema_for_ruleset(ruleset)
        self.agents = []
        self._np_random = None          # per-instance episode-seed generator, see reset()
        self.observation_spaces = {a: observation_space_for(observation_mode, schema, self.session.visual_config)
                                   for a in self.possible_agents}
        self.action_spaces = {a: action_space(schema) for a in self.possible_agents}

    def observation_space(self, agent): return self.observation_spaces[agent]
    def action_space(self, agent): return self.action_spaces[agent]

    def reset(self, seed=None, options=None):
        """Seeded episodes, with the same rules as ``UFCGymEnv.reset``.

        ``reset(seed=n)`` plays episode seed ``n`` (explicit seeds, including 0, are unchanged) and
        (re)initialises this environment's own episode-seed generator from ``n``. ``reset()`` without a
        seed draws the next episode seed from that generator, so equal initial seeds and equal reset
        schedules give equal episode sequences, and a later ``reset(seed=n)`` restarts the sequence.
        An environment that was never seeded initialises its generator once from OS entropy. Each
        instance owns its generator; instances never share random state. The episode seed actually
        played is ``infos[agent]["seeds"]["root"]`` and ``episode_seed_source`` says where it came
        from. ``MatchSession.reset(None)`` keeps its own "new random match" contract.
        """
        if seed is not None:
            if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 2**64:
                raise ValueError("seed must be an unsigned 64-bit integer or None")
            self._np_random, _ = seeding.np_random(int(seed))
            episode_seed, source = int(seed), "explicit"
        else:
            if self._np_random is None:
                self._np_random, _ = seeding.np_random(None)
            episode_seed = int(self._np_random.integers(0, 2**64, dtype=np.uint64))
            source = "wrapper_rng"
        obs = self.session.reset(episode_seed)
        self.agents = self.possible_agents.copy()
        for i, a in enumerate(self.agents): self.action_spaces[a].seed(self.session.seeds["policies"][i])
        seeds = deepcopy(self.session.seeds); seeds["episode_seed_source"] = source
        mode = self.session.observation_mode
        return ({a: observation_value(obs[i], mode) for i, a in enumerate(self.agents)},
                {a: {"seeds": deepcopy(seeds)} for a in self.agents})

    def step(self, actions):
        if not self.agents:
            if actions: raise ValueError("No active agents")
            return {}, {}, {}, {}, {}
        if set(actions) != set(self.agents): raise ValueError("Supply one action for every live agent")
        try: t = self.session.step(tuple(actions[a] for a in self.agents))
        except Exception:
            self.agents = []
            raise
        agents = self.agents.copy()
        if t.terminated or t.truncated: self.agents = []
        mode = self.session.observation_mode
        return ({a: observation_value(t.observations[i], mode) for i, a in enumerate(agents)},
                {a: t.rewards[i] for i, a in enumerate(agents)},
                {a: t.terminated for a in agents}, {a: t.truncated for a in agents},
                {a: deepcopy(t.info) for a in agents})

    def close(self): self.session.close()
