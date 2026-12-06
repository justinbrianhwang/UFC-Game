"""Gymnasium single-agent adapter with a separately reset opponent."""
from __future__ import annotations
from copy import deepcopy
import time
from typing import Any
import gymnasium as gym
from .core import MatchSession
from .schema import action_space, observation_space

class UFCGymEnv(gym.Env):
    metadata = {"render_modes": []}
    def __init__(self, fighter_a: int = 0, fighter_b: int = 1, rounds: int = 3, side: int = 0,
                 opponent: Any = None, max_steps: int = 20000, reward_config=None, render_mode=None):
        if side not in (0, 1): raise ValueError("side must be 0 or 1")
        if render_mode is not None: raise ValueError("Watch recorded traces with ufc-watch")
        if isinstance(opponent, dict):
            from .agents import load_agent
            opponent = load_agent(opponent)
        self.side = side; self.opponent = opponent
        agents = [None, None]; agents[1-side] = opponent
        self.session = MatchSession(fighter_a, fighter_b, rounds, tuple(agents), max_steps, reward_config)
        self.observation_space = observation_space(); self.action_space = action_space()

    def reset(self, *, seed=None, options=None):
        super().reset(seed=seed)
        observations = self.session.reset(seed)
        self.action_space.seed(self.session.seeds["root"])
        return observations[self.side].vector.copy(), {"seeds": deepcopy(self.session.seeds)}

    def step(self, action):
        if self.session.category != "running": raise RuntimeError("Reset before stepping")
        observations = self.session.observations()
        actions = [None, None]; actions[self.side] = action
        start = time.perf_counter()
        try: actions[1-self.side] = {} if self.opponent is None else self.opponent.act(observations[1-self.side])
        except Exception as exc: self.session._fail(exc)
        finally: self.session.latencies[1-self.side].append(time.perf_counter()-start)
        transition = self.session.step(tuple(actions))
        return (transition.observations[self.side].vector.copy(), transition.rewards[self.side],
                transition.terminated, transition.truncated, transition.info)

    def close(self):
        self.session.close()
