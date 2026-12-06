from pathlib import Path
import numpy as np
import pytest
from ufc_env import _core
from ufc_env.actions import InvalidActionError, to_native, validate_action
from ufc_env.core import AgentFailure, MatchSession
from ufc_env.gym_env import UFCGymEnv
from ufc_env.pettingzoo_env import UFCParallelEnv
from ufc_env.schema import observation_spec, observation_space


def test_seed_zero_reset_and_isolation():
    a = MatchSession(); b = MatchSession()
    a.reset(0); b.reset(0)
    assert a.seeds == b.seeds and a.seeds['native'] != 0
    initial = _core.hash_observation(b.raw)
    for _ in range(130): a.step(({}, {}))
    assert _core.hash_observation(b.raw) == initial
    a.reset(0)
    assert _core.hash_observation(a.raw) == initial


def test_reproducible_commands():
    def run():
        s = MatchSession(); s.reset(42)
        return [_core.hash_observation(s.step(({'moveDir': 1, 'hasAttack': True}, {})) and s.raw) for _ in range(200)]
    assert run() == run()


def test_schema_and_coordinates():
    s = MatchSession(); obs = s.reset(1)
    assert len(obs[0].vector) == observation_spec()['shape'][0]
    assert all(observation_space().contains(o.vector) for o in obs)
    assert obs[0].to_dict()['self.signed_distance'] > 0
    assert obs[1].to_dict()['self.signed_distance'] > 0
    assert to_native({'moveDir': 1}, -1).moveDir == -1
    assert to_native({'moveDir': -1}, -1).moveDir == 1
    s.native.step(_core.FighterCommand(), _core.FighterCommand(), 2.1)
    s.raw = s.native.observe()
    before = s.raw.distance
    s.step(({'moveDir': 1}, {'moveDir': 1}))
    assert s.raw.distance < before


@pytest.mark.parametrize('action', [[], [1, 0, 0, 12, 0], [1., 0., 0., 0., 0.],
                                   {'moveDir': float('nan')}, {'moveDir': float('inf')},
                                   {'attack': 11}, {'guard': 2}, {'unknown': 1}])
def test_invalid_action(action):
    with pytest.raises(InvalidActionError): validate_action(action)


def test_buffered_input_and_edges():
    env = _core.FightEnv(0, 1); env.reset(20)
    noop = _core.FighterCommand(); env.step(noop, noop, 2.1)
    jab = validate_action({'hasAttack': True})
    # One long control step has only one attack edge, despite many internal substeps.
    env.step(jab, noop, 1.0)
    assert env.stats(0)['attempts'] == 1
    env.step(jab, noop)
    for _ in range(60):
        if int(env.observe().fighters[0].phase) == 3: break
        env.step(noop, noop)
    assert int(env.observe().fighters[0].phase) == 3
    env.step(validate_action({'hasAttack': True, 'attack': 1}), noop)
    for _ in range(60): env.step(noop, noop)
    assert env.stats(0)['attempts'] == 3
    # Sustained movement is integrated across all substeps, not only the first.
    env.reset(20); env.step(noop, noop, 2.1)
    start = env.observe().fighters[0].x
    env.step(validate_action({'moveDir': -1, 'guard': True}), noop, .1)
    assert start - env.observe().fighters[0].x > 10
    assert int(env.observe().fighters[0].state) == 3


def test_atomic_submission_and_failure():
    class Spy:
        def reset(self, seed, metadata): self.seen = []
        def act(self, obs): self.seen.append(obs.to_dict()); return {'hasAttack': True}
        def close(self): pass
    a, b = Spy(), Spy()
    s = MatchSession(agents=(a,b)); s.reset(0)
    before = s.observations()[1].to_dict()
    s.step()
    assert b.seen[0] == before and s.steps == 1
    state = _core.hash_observation(s.raw)
    with pytest.raises(AgentFailure): s.step(({}, {'moveDir': float('nan')}))
    assert s.category == 'failed' and _core.hash_observation(s.raw) == state


def test_termination_truncation_single_reward():
    s = MatchSession(max_steps=1); s.reset(1)
    t = s.step(({}, {}))
    assert t.truncated and not t.terminated and t.rewards == (0., 0.)
    with pytest.raises(RuntimeError): s.step(({}, {}))
    s = MatchSession(rounds=1, max_steps=5000); s.reset(1)
    # Advance the same native environment near the bell to avoid a long Python loop.
    s.native.step(_core.FighterCommand(), _core.FighterCommand(), 62.)
    s.raw = s.native.observe()
    t = s.step(({}, {}))
    assert t.terminated and not t.truncated and s.category == 'natural'
    assert s.native.result()['winner'] == -1 and t.rewards == (0., 0.)
    with pytest.raises(RuntimeError): s.step(({}, {}))
    s.reset(1); assert s.returns == [0.,0.] and s.category == 'running'


@pytest.mark.parametrize("side", [0, 1])
def test_gymnasium_contract(side):
    from gymnasium.utils.env_checker import check_env
    env = UFCGymEnv(max_steps=100, side=side)
    check_env(env, skip_render_check=True)
    env.close()


def test_pettingzoo_contract():
    from pettingzoo.test import parallel_api_test
    env = UFCParallelEnv(max_steps=50)
    parallel_api_test(env, num_cycles=100)
    env.close()


def test_trace_replay_and_native_fixture(tmp_path):
    env = _core.FightEnv(0,1); env.reset(_core.native_seed_for(0)); env.start_recording('test', '{}')
    for _ in range(150): env.step(validate_action({'moveDir': 1}), validate_action({'moveDir': -1}))
    path = tmp_path / '\u03b1_\ud55c.ufctrace'
    env.save_trace(str(path))
    result = _core.replay_and_verify(str(path))
    assert result['verified'] and result['steps'] == 150
    player = _core.TracePlayer(str(path))
    while not player.done: assert player.step_once()
    assert _core.hash_observation(player.observe()) == _core.hash_observation(env.observe())
    fixture = Path(__file__).parent / 'data/native_fixture.ufctrace'
    assert _core.replay_and_verify(str(fixture))['verified']
    # Parse the natively produced commands and compare every native-produced hash via Python stepping.
    lines = fixture.read_text().splitlines(); split = lines.index('---')
    header = dict(line.split('=',1) for line in lines[1:split])
    e = _core.FightEnv(int(header['fighter_a']), int(header['fighter_b']), int(header['rounds']))
    e.reset(int(header['native_seed']))
    for line in lines[split+1:-1]:
        parts = line.split(); commands=[]
        for side in range(2):
            p=parts[side*8:side*8+8]
            commands.append(validate_action(dict(zip(('moveDir','fastStep','guard','slip','duck','hasAttack','attack','special'),
                                                   [float(p[0])]+list(map(int,p[1:]))))))
        result=e.step(*commands,float(header['control_dt']))
        assert _core.hash_observation(result.observation) == int(parts[-1],16)
