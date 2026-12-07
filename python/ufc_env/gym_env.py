"""Gymnasium single-agent adapter with a separately reset opponent."""
from __future__ import annotations
from copy import deepcopy
import time
from typing import Any
import gymnasium as gym
import numpy as np
from .core import MatchSession
from gymnasium import spaces
from .schema import action_space, observation_space, schema_for_ruleset


def observation_space_for(mode: str, schema: int, visual=None):
    """Gymnasium space of one side's observation in a mode (state, rgb, multimodal, semantic)."""
    import string
    if mode == "state": return observation_space(schema)
    if mode == "semantic": return spaces.Text(max_length=4000, charset=string.printable)
    image = spaces.Box(0, 255, shape=visual.shape, dtype=np.uint8)
    if mode == "rgb": return image
    return spaces.Dict({"state": observation_space(schema), "rgb": image})


def observation_value(obs, mode: str):
    if mode == "state": return obs.vector.copy()
    if mode == "semantic": return obs.text
    if mode == "rgb": return obs.image.copy()
    return {"state": obs.vector.copy(), "rgb": obs.image.copy()}

class Seed(int):
    """A seed value in an info dict: a plain int for every use (arithmetic, ``json.dumps``), but not of
    type ``int`` exactly, so Gymnasium's vector environments collect it into an object array instead
    of an int64 array (which overflows for uint64 seeds >= 2**63)."""
    __slots__ = ()
    def __repr__(self) -> str: return int.__repr__(self)


def _vector_safe(seeds: dict) -> dict:
    out = {}
    for key, value in seeds.items():
        if isinstance(value, bool) or not isinstance(value, (int, list)): out[key] = value
        elif isinstance(value, list): out[key] = [Seed(v) if isinstance(v, int) else v for v in value]
        else: out[key] = Seed(value)
    return out


class UFCGymEnv(gym.Env):
    metadata = {"render_modes": []}
    def __init__(self, fighter_a: int = 0, fighter_b: int = 1, rounds: int = 3, side: int = 0,
                 opponent: Any = None, max_steps: int = 20000, reward_config=None, render_mode=None,
                 ruleset: str = "legacy", observation_mode: str = "state", visual_config=None, perturbation=None):
        if side not in (0, 1): raise ValueError("side must be 0 or 1")
        if render_mode is not None: raise ValueError("Watch recorded traces with ufc-watch")
        if isinstance(opponent, dict):
            from .agents import load_agent
            opponent = load_agent(opponent)
        self.side = side; self.opponent = opponent
        agents = [None, None]; agents[1-side] = opponent
        self.session = MatchSession(fighter_a, fighter_b, rounds, tuple(agents), max_steps, reward_config, ruleset,
                                    observation_mode, visual_config, perturbation)
        schema = schema_for_ruleset(ruleset)
        self.observation_space = observation_space_for(observation_mode, schema, self.session.visual_config)
        self.action_space = action_space(schema)

    def reset(self, *, seed=None, options=None):
        """Standard Gymnasium seeding.

        ``reset(seed=n)`` (re)initialises the wrapper RNG ``self.np_random`` and plays episode seed ``n``
        (explicit seeds, including 0, behave exactly as before). ``reset()`` without a seed draws the next
        episode seed from that RNG, so two environments created and reset with the same seed schedule play
        the same sequence of episodes; an environment that was never seeded initialises its RNG from OS
        entropy on the first reset. ``MatchSession.reset(None)`` itself is unchanged.
        """
        super().reset(seed=seed)
        if seed is None:
            episode_seed = int(self.np_random.integers(0, 2**64, dtype=np.uint64))
            source = "wrapper_rng"
        else:
            episode_seed = seed
            source = "explicit"
        observations = self.session.reset(episode_seed)
        self.action_space.seed(self.session.seeds["root"])
        seeds = deepcopy(self.session.seeds)
        seeds["episode_seed_source"] = source
        info = {"seeds": _vector_safe(seeds)}
        if self.session.schema == 2: info["action_mask"] = self.session.action_mask(self.side)
        return observation_value(observations[self.side], self.session.observation_mode), info

    def step(self, action):
        if self.session.category != "running": raise RuntimeError("Reset before stepping")
        observations = self.session.observations()
        actions = [None, None]; actions[self.side] = action
        start = time.perf_counter()
        try: actions[1-self.side] = {} if self.opponent is None else self.opponent.act(observations[1-self.side])
        except Exception as exc: self.session._fail(exc)
        finally: self.session.latencies[1-self.side].append(time.perf_counter()-start)
        transition = self.session.step(tuple(actions))
        info = dict(transition.info); info["seeds"] = _vector_safe(info["seeds"])
        if self.session.schema == 2 and self.session.category == "running":
            info["action_mask"] = self.session.action_mask(self.side)
        return (observation_value(transition.observations[self.side], self.session.observation_mode), transition.rewards[self.side],
                transition.terminated, transition.truncated, info)

    def close(self):
        self.session.close()
