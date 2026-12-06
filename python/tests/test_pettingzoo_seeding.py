"""Regression coverage for reproducible PettingZoo episode sequences."""
import numpy as np
import pytest

from ufc_env import _core
from ufc_env import pettingzoo_env
from ufc_env.pettingzoo_env import UFCParallelEnv


@pytest.mark.parametrize("seed", [0, 123, 2**64 - 1, np.uint64(42)])
def test_parallel_seeded_episode_sequence(seed):
    a = UFCParallelEnv(max_steps=160)
    b = UFCParallelEnv(max_steps=160)
    roots = []
    try:
        for episode in range(3):
            obs_a, info_a = a.reset(seed=seed if episode == 0 else None)
            obs_b, info_b = b.reset(seed=seed if episode == 0 else None)
            assert info_a == info_b
            seeds = info_a["fighter_0"]["seeds"]
            assert seeds == info_a["fighter_1"]["seeds"]
            assert seeds["episode_seed_source"] == ("explicit" if episode == 0 else "wrapper_rng")
            assert seeds["native"] == _core.native_seed_for(seeds["root"])
            assert seeds["native"] != 0
            if episode == 0:
                assert seeds["root"] == int(seed)
            roots.append(seeds["root"])
            for agent in a.agents:
                np.testing.assert_array_equal(obs_a[agent], obs_b[agent])

            while a.agents:
                actions_a = {agent: a.action_space(agent).sample() for agent in a.agents}
                actions_b = {agent: b.action_space(agent).sample() for agent in b.agents}
                for agent in a.agents:
                    np.testing.assert_array_equal(actions_a[agent], actions_b[agent])
                next_a, *rest_a = a.step(actions_a)
                next_b, *rest_b = b.step(actions_b)
                assert rest_a == rest_b
                assert a.agents == b.agents
                for agent in next_a:
                    np.testing.assert_array_equal(next_a[agent], next_b[agent])
                assert _core.hash_observation(a.session.raw) == _core.hash_observation(b.session.raw)
        assert len(set(roots)) == len(roots)
    finally:
        a.close()
        b.close()


def test_parallel_reseeding_restarts_episode_sequence():
    env = UFCParallelEnv(max_steps=1)

    def collect():
        sequence = []
        for seed in (17, None, None, None):
            _, infos = env.reset(seed=seed)
            samples = tuple(tuple(env.action_space(agent).sample()) for agent in env.agents)
            sequence.append((infos["fighter_0"]["seeds"], samples))
        return sequence

    try:
        assert collect() == collect()
    finally:
        env.close()


def test_parallel_environment_and_action_rngs_are_independent():
    a = UFCParallelEnv()
    b = UFCParallelEnv()
    try:
        a.reset(seed=991)
        b.reset(seed=991)
        # Advancing one environment or sampling its action spaces must not consume
        # the other environment's next-episode RNG, or its own wrapper RNG.
        for _ in range(20):
            a.step({agent: a.action_space(agent).sample() for agent in a.agents})
        _, next_a = a.reset()
        _, second_a = a.reset()
        _, next_b = b.reset()
        _, second_b = b.reset()
        assert next_a == next_b
        assert second_a == second_b
    finally:
        a.close()
        b.close()


def test_parallel_first_unseeded_reset_initializes_entropy_once(monkeypatch):
    original = pettingzoo_env.seeding.np_random
    entropy_calls = []

    def seeded_entropy(seed=None):
        if seed is None:
            entropy_calls.append(None)
            seed = 1984
        return original(seed)

    monkeypatch.setattr(pettingzoo_env.seeding, "np_random", seeded_entropy)
    env = UFCParallelEnv()
    reference = UFCParallelEnv()
    try:
        reference.reset(seed=1984)
        for _ in range(3):
            _, actual = env.reset()
            _, expected = reference.reset()
            assert actual == expected
        assert entropy_calls == [None]
    finally:
        env.close()
        reference.close()


@pytest.mark.parametrize("seed", [-1, 2**64, True, 1.5, "1"])
def test_parallel_invalid_seed_does_not_replace_episode_rng(seed):
    env = UFCParallelEnv()
    reference = UFCParallelEnv()
    try:
        env.reset(seed=7)
        reference.reset(seed=7)
        with pytest.raises(ValueError, match="unsigned 64-bit"):
            env.reset(seed=seed)
        assert env.reset()[1] == reference.reset()[1]
    finally:
        env.close()
        reference.close()
