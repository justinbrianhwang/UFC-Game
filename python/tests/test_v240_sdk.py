"""SDK v2 (advanced ruleset): schemas, actions, masks, rewards, interfaces, traces, live protocol 2, evaluation."""
import json
from pathlib import Path

import numpy as np
import pytest

from ufc_env import _core
from ufc_env.actions import InvalidActionError, validate_action
from ufc_env.agents import NativeAIAgent, NoopAgent, ScriptedAgent
from ufc_env.client import SimulationClient
from ufc_env.core import MatchSession
from ufc_env.evaluation import gameplay_identity, run_evaluation, schedule_with_report
from ufc_env.gym_env import UFCGymEnv
from ufc_env.pettingzoo_env import UFCParallelEnv
from ufc_env.rewards import AdvancedRewardConfig, RewardConfig, reward_from_dict
from ufc_env.schema import (ACTION_NVECS, ACTION_NVECS_V2, GRAPPLE_ACTIONS, action_space, observation_space,
                            observation_spec)
from ufc_env.server import LocalServer


class GrappleScript(NoopAgent):
    """Public-observation script: close the distance, shoot, advance, choke or armbar when legal."""
    def reset(self, seed, metadata):
        self.t = 0
    def act(self, observation):
        d = observation.to_dict(); self.t += 1
        if d['position.ground']:
            if d['self.ground_role.top']:
                if d['ground.back_control'] or d['ground.mount']: return {'grapple': 'choke'}
                return {'grapple': 'control'}
            return {'grapple': 'escape' if not d['ground.full_guard'] else 'stand_up'}
        if d['position.clinch']: return {'grapple': 'takedown' if self.t % 20 == 0 else 'control'}
        distance = abs(d['self.signed_distance']) * 1420
        if distance < 160 and self.t % 15 == 0: return {'grapple': 'takedown'}
        return {'moveDir': 1, 'hasAttack': self.t % 25 == 0, 'attack': 0}


# ------------------------------------------------------------------ schemas

def test_schema_2_extends_schema_1_exactly():
    s1, s2 = observation_spec(1), observation_spec(2)
    assert s1['shape'] == [109] and s2['shape'] == [164]
    assert [f['name'] for f in s2['fields'][:109]] == [f['name'] for f in s1['fields']]
    assert len({f['name'] for f in s2['fields']}) == 164
    json.dumps(s2)                                    # machine-readable
    assert observation_space(2).shape == (164,) and action_space(2) == action_space(2)
    assert tuple(action_space(2).nvec) == ACTION_NVECS_V2 and tuple(action_space(1).nvec) == ACTION_NVECS
    with pytest.raises(ValueError): observation_spec(3)


def test_legacy_session_is_unchanged():
    s = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Hard')))
    obs = s.reset(7)
    assert obs[0].vector.shape == (109,) and obs[0].schema == 1
    assert 'advanced' not in s.raw.to_dict()
    t = s.step()
    assert set(t.info) == {'category', 'steps', 'seeds', 'result', 'stats'}
    assert 'grappling' not in t.info['stats'][0]
    assert s.native.ruleset == 'legacy' and s.action_mask(0).shape == (22,) and s.action_mask(0).all()


@pytest.mark.parametrize('seed', [0, 2**64 - 1])
def test_advanced_session_explicit_seeds_and_determinism(seed):
    def run():
        s = MatchSession(6, 7, agents=(NativeAIAgent('Hard'), NativeAIAgent('Normal')), ruleset='advanced', max_steps=3000)
        obs = s.reset(seed)
        assert obs[0].vector.shape == (164,) and obs[0].schema == 2
        hashes = []
        while s.category == 'running':
            s.step(); hashes.append(s.native.advanced_hash())
        return hashes, s.category, s.native.grappling(0)
    a, b = run(), run()
    assert a == b


# ------------------------------------------------------------------ actions and masks

def test_action_schema_2_validation():
    cmd = validate_action(np.array([2, 1, 0, 3, 0, 3, 0, 0]), 2)
    assert cmd.moveDir == 1 and cmd.guard and cmd.hasAttack and int(cmd.attack) == 2 and cmd.grapple == _core.GrappleAction.Takedown
    feint = validate_action(np.array([1, 0, 0, 2, 0, 0, 0, 1]), 2)
    assert feint.feint and not feint.hasAttack and int(feint.attack) == 1
    assert validate_action({'grapple': 'armbar', 'switchStance': True}, 2).grapple == _core.GrappleAction.Armbar
    for bad in (np.array([1, 0, 0, 0, 0]), np.array([1, 0, 0, 0, 0, 13, 0, 0]), np.array([1, 0, 0, 0, 0, 0, 2, 0]),
                {'grapple': 'flying_armbar'}, {'grapple': True}, {'grapple': 1.5}, {'teleport': 1}):
        with pytest.raises(InvalidActionError): validate_action(bad, 2)
    with pytest.raises(InvalidActionError): validate_action({'grapple': 'takedown'}, 1)   # not part of schema 1
    with pytest.raises(InvalidActionError): validate_action(np.array([1, 0, 0, 0, 0, 0, 0, 0]), 1)


def test_action_mask_matches_engine_and_masked_choices_are_noops():
    s = MatchSession(7, 1, ruleset='advanced')
    s.reset(3)
    while s.raw.roundPhase != _core.RoundPhase.Fighting: s.step(({}, {}))
    mask = s.action_mask(0)
    assert mask.shape == (39,)
    start = sum(ACTION_NVECS_V2[:5])
    grapple = mask[start:start + 13]
    assert grapple[GRAPPLE_ACTIONS.index('none')] and not grapple[GRAPPLE_ACTIONS.index('takedown')]   # 400 px apart
    assert not grapple[GRAPPLE_ACTIONS.index('choke')]
    before = s.native.advanced_hash()
    rejected = s.native.grappling(0)['rejected_actions']
    s.step(({'grapple': 'choke'}, {}))                   # masked: a tactical no-op, not an error
    assert s.native.grappling(0)['rejected_actions'] == rejected + 1
    # same step without the masked request gives the same state
    s2 = MatchSession(7, 1, ruleset='advanced'); s2.reset(3)
    while s2.raw.roundPhase != _core.RoundPhase.Fighting: s2.step(({}, {}))
    s2.step(({}, {}))
    assert s2.native.observe().to_dict()['fighters'] == s.native.observe().to_dict()['fighters']
    assert before != 0


# ------------------------------------------------------------------ rewards

def test_reward_v2_terminal_once_and_shaping_telescopes():
    cfg = AdvancedRewardConfig(position=0.5, submission=0.5)
    s = MatchSession(7, 1, agents=(GrappleScript(), NoopAgent()), ruleset='advanced', reward_config=cfg, max_steps=20000)
    s.reset(11)
    terminal = shaping = 0.0
    ground_seen = False
    while s.category == 'running':
        t = s.step()
        parts = t.info['reward_components'][0]
        assert set(parts) == {'damage_dealt', 'damage_taken', 'knockdowns', 'stamina', 'terminal', 'shaping'}
        terminal += parts['terminal']; shaping += parts['shaping']
        ground_seen |= s.raw.to_dict()['advanced']['position'] == 2
    assert ground_seen and s.category == 'natural'
    assert terminal in (1.0, -1.0, 0.0) and abs(shaping) < 1e-5            # potential returns to 0 at termination
    assert s.native.result()['winner'] in (0, 1, -1)
    with pytest.raises(ValueError): reward_from_dict({'version': 'reward_v2'}, 'legacy')
    with pytest.raises(ValueError): MatchSession(0, 1, reward_config=AdvancedRewardConfig())
    assert isinstance(reward_from_dict(None, 'legacy'), RewardConfig)
    assert isinstance(reward_from_dict(None, 'advanced'), AdvancedRewardConfig)
    with pytest.raises(ValueError): AdvancedRewardConfig(gamma=0)


def test_position_cycling_cannot_farm_shaping():
    cfg = AdvancedRewardConfig(position=1.0, submission=1.0)
    s = MatchSession(7, 7, ruleset='advanced', reward_config=cfg)
    s.reset(5)
    # repeatedly gain and lose positions: summed shaping equals the potential difference only
    adv = lambda: s.raw.to_dict()['advanced']
    start_phi = cfg.potential(adv(), 0)
    total = 0.0
    for i in range(4000):
        if s.category != 'running': break
        a = {'grapple': 'control'} if i % 400 < 300 else {'grapple': 'escape'}
        b = {'grapple': 'escape'} if i % 400 >= 300 else {}
        if i % 50 == 0 and adv()['position'] == 0: a = {'grapple': 'takedown', 'moveDir': 1}
        elif adv()['position'] == 0: a = {'moveDir': 1}
        t = s.step((a, b)); total += t.info['reward_components'][0]['shaping']
    end_phi = 0.0 if s.category == 'natural' else cfg.potential(adv(), 0)
    assert abs(total - (end_phi - start_phi)) < 1e-4


# ------------------------------------------------------------------ interfaces

def test_gymnasium_and_pettingzoo_checkers_advanced():
    from gymnasium.utils.env_checker import check_env
    from pettingzoo.test import parallel_api_test, parallel_seed_test
    env = UFCGymEnv(6, 7, ruleset='advanced', opponent={'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Easy'}})
    check_env(env, skip_render_check=True)
    obs, info = env.reset(seed=0)
    assert obs.shape == (164,) and info['action_mask'].shape == (39,)
    env.close()
    parallel_api_test(UFCParallelEnv(6, 7, ruleset='advanced', max_steps=400), num_cycles=150)
    parallel_seed_test(lambda: UFCParallelEnv(6, 7, ruleset='advanced', max_steps=300))


def test_trace_schema_2_from_python(tmp_path):
    s = MatchSession(7, 6, agents=(GrappleScript(), NativeAIAgent('Normal')), ruleset='advanced', max_steps=4000)
    s.reset(21)
    s.native.start_recording('py', '{}')
    while s.category == 'running': s.step()
    trace = s.native.trace()
    assert trace['header']['schema_version'] == 2 and trace['header']['ruleset'] == 'advanced'
    path = tmp_path / 'adv.ufctrace'
    s.native.save_trace(str(path))
    assert path.read_text(encoding='utf-8').startswith('UFCTRACE 2')
    r = _core.replay_and_verify(str(path))
    assert r['verified'] and r['steps'] == r['step_count'] == len(trace['steps'])


# ------------------------------------------------------------------ live protocol 2

@pytest.fixture
def server(tmp_path):
    with LocalServer(port=0, trace_dir=str(tmp_path / 'traces'), reattach_timeout=2.0) as srv:
        yield srv


@pytest.mark.parametrize('seed', [0, 9])
def test_live_advanced_equals_matchsession(server, seed, tmp_path):
    local = MatchSession(7, 1, agents=(GrappleScript(), NativeAIAgent('Hard')), ruleset='advanced', max_steps=6000)
    local.reset(seed)
    lh, lr = [], []
    while local.category == 'running':
        t = local.step(); lh.append(local.native.advanced_hash()); lr.append(t.rewards)
    with SimulationClient(server.host, server.port, timeout=20) as c:
        m = c.create_match(7, 1, controllers=('external', 'native:Hard'), max_steps=6000, ruleset='advanced', record=True)
        agent = GrappleScript()
        obs = m.reset(seed); agent.reset(m.seeds['policies'][0], {})
        hh, rr = [], []
        while not m.done:
            t = m.step({'fighter_0': agent.act(obs['fighter_0'])}); obs = t.observations
            hh.append(int(t.info['hash'], 16)); rr.append((t.rewards['fighter_0'], t.rewards['fighter_1']))
        assert t.info['stats'][0]['grappling']['takedown_attempts'] == local.native.grappling(0)['takedown_attempts']
        trace = t.info['trace']
        m.close()
    assert hh == lh and rr == [tuple(x) for x in lr]
    assert _core.replay_and_verify(str(tmp_path / 'traces' / trace))['verified']


def test_protocol_1_clients_cannot_use_advanced_sessions(server):
    with SimulationClient(server.host, server.port, timeout=10) as new:
        m = new.create_match(0, 1, ruleset='advanced')
        with SimulationClient(server.host, server.port, timeout=10, protocol=1) as old:
            with pytest.raises(Exception) as err:
                old.attach(m.id, m.owner_token)
            assert 'protocol_required' in str(err.value) or getattr(err.value, 'code', '') == 'protocol_required'
            legacy = old.create_match(0, 1)          # Legacy sessions keep working on protocol 1
            legacy.reset(1)
            legacy.step({'fighter_0': {}, 'fighter_1': {}})
            legacy.close()
        m.close()


# ------------------------------------------------------------------ evaluation

def _config(ruleset):
    return {'ruleset': ruleset, 'agents': {'g': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Hard'}},
                                           'n': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Normal'}}},
            'matchups': [{'agent_a': 'g', 'agent_b': 'n', 'fighters_a': [6, 7], 'fighters_b': [7]}],
            'seeds': [20000, 20001], 'max_steps': 6000, 'side_swap': True}


def test_advanced_evaluation_parallel_equals_serial_and_identities(tmp_path):
    cfg = _config('advanced')
    m1 = run_evaluation(cfg, tmp_path / 'w1', workers=1)
    m2 = run_evaluation(cfg, tmp_path / 'w2', workers=2)
    rows = lambda d: [json.loads(l) for l in (d / 'matches.jsonl').read_text(encoding='utf-8').splitlines()]
    timing = {'latency_a', 'latency_b'}
    r1 = [{k: v for k, v in r.items() if k not in timing} for r in rows(tmp_path / 'w1')]
    r2 = [{k: v for k, v in r.items() if k not in timing} for r in rows(tmp_path / 'w2')]
    assert r1 == r2 and all(r['ruleset'] == 'advanced' and 'grappling_a' in r for r in r1)
    manifest = json.loads((tmp_path / 'w1' / 'manifest.json').read_text(encoding='utf-8'))
    assert manifest['ruleset'] == 'advanced' and manifest['observation_schema_version'] == 2
    assert m1['status'] == m2['status'] == 'complete'
    # the same schedule under the Legacy ruleset has different gameplay identities; Legacy ids omit the key
    legacy_jobs, _ = schedule_with_report(_config('legacy'))
    adv_jobs, _ = schedule_with_report(cfg)
    assert {j['gameplay_id'] for j in legacy_jobs}.isdisjoint({j['gameplay_id'] for j in adv_jobs})
    no_key = dict(_config('legacy')); no_key.pop('ruleset')
    assert [gameplay_identity(no_key, j) for j in legacy_jobs] == [j['gameplay_id'] for j in legacy_jobs]
    with pytest.raises(ValueError): schedule_with_report({**cfg, 'ruleset': 'expert'})


def test_machine_readable_specs_are_current():
    import subprocess, sys
    tool = Path(__file__).resolve().parents[2] / 'tools' / 'export_specs.py'
    if not tool.is_file(): pytest.skip('tools/ is not part of this source tree (sdist)')
    r = subprocess.run([sys.executable, str(tool), '--check'], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stdout + r.stderr
