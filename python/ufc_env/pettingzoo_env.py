"""PettingZoo simultaneous-action ParallelEnv adapter."""
from __future__ import annotations
from copy import deepcopy
from pettingzoo import ParallelEnv
from .core import MatchSession
from .schema import action_space, observation_space

class UFCParallelEnv(ParallelEnv):
    metadata = {"name": "ufc_v1", "render_modes": [], "is_parallelizable": True}
    possible_agents = ["fighter_0", "fighter_1"]

    def __init__(self, fighter_a=0, fighter_b=1, rounds=3, max_steps=20000, reward_config=None, render_mode=None):
        if render_mode is not None: raise ValueError("Watch recorded traces with ufc-watch")
        self.render_mode = render_mode
        self.session = MatchSession(fighter_a, fighter_b, rounds, max_steps=max_steps, reward_config=reward_config)
        self.agents = []
        self.observation_spaces = {a: observation_space() for a in self.possible_agents}
        self.action_spaces = {a: action_space() for a in self.possible_agents}

    def observation_space(self, agent): return self.observation_spaces[agent]
    def action_space(self, agent): return self.action_spaces[agent]

    def reset(self, seed=None, options=None):
        obs = self.session.reset(seed)
        self.agents = self.possible_agents.copy()
        for i, a in enumerate(self.agents): self.action_spaces[a].seed(self.session.seeds["policies"][i])
        return ({a: obs[i].vector.copy() for i, a in enumerate(self.agents)},
                {a: {"seeds": deepcopy(self.session.seeds)} for a in self.agents})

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
        return ({a: t.observations[i].vector.copy() for i, a in enumerate(agents)},
                {a: t.rewards[i] for i, a in enumerate(agents)},
                {a: t.terminated for a in agents}, {a: t.truncated for a in agents},
                {a: deepcopy(t.info) for a in agents})

    def close(self): self.session.close()
