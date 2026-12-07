"""Gymnasium wrappers used by the model zoo (NumPy only)."""
from __future__ import annotations

from collections import deque

import gymnasium as gym
import numpy as np

from .catalogue import action_table


class CatalogueWrapper(gym.ActionWrapper):
    """Discrete(n) over a published action catalogue -> the underlying MultiDiscrete action."""
    def __init__(self, env: gym.Env, schema: int):
        super().__init__(env)
        self.table = action_table(schema)
        self.action_space = gym.spaces.Discrete(len(self.table))

    def action(self, action):
        return self.table[int(action)].copy()


class HistoryBuffer:
    """The last W observations, oldest first, plus a validity column (1 = real step, 0 = before the episode).

    Reset fills with zeros (validity 0) and appends the first observation; nothing crosses episodes. Used by
    ``HistoryWrapper`` in training and by the frozen agent in evaluation, so both see identical inputs.
    """
    def __init__(self, window: int, features: int):
        self.window, self.features = window, features
        self.rows: deque[np.ndarray] = deque(maxlen=window)

    def reset(self, obs: np.ndarray) -> np.ndarray:
        self.rows.clear()
        for _ in range(self.window - 1): self.rows.append(np.zeros(self.features + 1, dtype=np.float32))
        return self.push(obs)

    def push(self, obs: np.ndarray) -> np.ndarray:
        self.rows.append(np.concatenate([np.asarray(obs, dtype=np.float32), np.ones(1, dtype=np.float32)]))
        return np.stack(self.rows)


class HistoryWrapper(gym.ObservationWrapper):
    def __init__(self, env: gym.Env, window: int = 8):
        super().__init__(env)
        features = env.observation_space.shape[0]
        low = np.concatenate([env.observation_space.low, [0.0]]).astype(np.float32)
        high = np.concatenate([env.observation_space.high, [1.0]]).astype(np.float32)
        self.buffer = HistoryBuffer(window, features)
        self.observation_space = gym.spaces.Box(np.tile(low, (window, 1)), np.tile(high, (window, 1)), dtype=np.float32)

    def reset(self, **kwargs):
        obs, info = self.env.reset(**kwargs)
        return self.buffer.reset(obs), info

    def observation(self, observation):
        return self.buffer.push(observation)

    def step(self, action):
        obs, reward, terminated, truncated, info = self.env.step(action)
        return self.buffer.push(obs), reward, terminated, truncated, info
