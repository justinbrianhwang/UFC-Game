"""Live client/server tests over real loopback sockets (server in a background thread)."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import threading
import time

import numpy as np
import pytest

from ufc_env import _core
from ufc_env.actions import InvalidActionError
from ufc_env.agents import NativeAIAgent, ScriptedAgent
from ufc_env.client import ProtocolError, SimulationClient, play_live_match, policy_seeds_for
from ufc_env.core import MatchSession
from ufc_env.server import LocalServer


@pytest.fixture
def server(tmp_path):
    with LocalServer(port=0, trace_dir=str(tmp_path / 'traces'), reattach_timeout=2.0) as s:
        yield s


def _client(server, **kw):
    return SimulationClient(server.host, server.port, timeout=20, **kw)


def _raw(server):
    sock = socket.create_connection((server.host, server.port), timeout=10)
    f = sock.makefile('rwb')
    def call(obj_or_bytes):
        f.write(obj_or_bytes if isinstance(obj_or_bytes, bytes) else json.dumps(obj_or_bytes).encode() + b'\n'); f.flush()
        line = f.readline()
        return json.loads(line) if line else None
    return sock, f, call


def _local_match(seed, fighters=(0, 1), difficulty='Hard', max_steps=20000):
    session = MatchSession(*fighters, agents=(ScriptedAgent(), NativeAIAgent(difficulty)), max_steps=max_steps)
    session.reset(seed)
    hashes, rewards = [], []
    while session.category == 'running':
        t = session.step()
        hashes.append(_core.hash_observation(session.native.observe())); rewards.append(t.rewards)
    out = dict(category=session.category, hashes=hashes, rewards=rewards, result=session.native.result(),
               stats=[session.native.stats(i) for i in range(2)], returns=list(session.returns))
    session.close()
    return out


def _live_match(client, seed, fighters=(0, 1), difficulty='Hard', max_steps=20000, record=False):
    match = client.create_match(*fighters, controllers=('external', f'native:{difficulty}'), max_steps=max_steps,
                                names=('scripted', f'native {difficulty}'), record=record)
    agent = ScriptedAgent()
    obs = match.reset(seed)
    agent.reset(match.seeds['policies'][0], {})
    hashes, rewards = [], []
    while not match.done:
        t = match.step({'fighter_0': agent.act(obs['fighter_0'])})
        obs = t.observations
        hashes.append(int(t.info['hash'], 16)); rewards.append((t.rewards['fighter_0'], t.rewards['fighter_1']))
    out = dict(category=match.category, hashes=hashes, rewards=rewards, result=match.result(), stats=match.stats,
               returns=list(match.returns), trace=match.last_transition.info['trace'], match=match)
    return out


# ------------------------------------------------------------------ consistency with MatchSession

@pytest.mark.parametrize('seed', [0, 42])
def test_live_match_equals_matchsession(server, seed):
    local = _local_match(seed)
    with _client(server) as c:
        live = _live_match(c, seed)
        live['match'].close()
    assert live['hashes'] == local['hashes']
    assert live['rewards'] == local['rewards'] and live['returns'] == local['returns']
    assert live['category'] == local['category'] == 'natural'
    assert live['stats'] == local['stats']
    for key in ('winner', 'method', 'round', 'score'):
        assert live['result'][key] == local['result'][key]


def test_repeated_seeded_runs_and_independent_sessions(server):
    with _client(server) as c1, _client(server) as c2:
        m1 = c1.create_match(0, 3, controllers=('external', 'native:Normal'), max_steps=300)
        m2 = c2.create_match(0, 3, controllers=('external', 'native:Normal'), max_steps=300)
        o1, o2 = m1.reset(7), m2.reset(7)
        a1, a2 = ScriptedAgent(), ScriptedAgent(); a1.reset(m1.seeds['policies'][0], {}); a2.reset(m2.seeds['policies'][0], {})
        h1, h2 = [], []
        while not m1.done:          # interleave two sessions on two connections
            h1.append(m1.step({'fighter_0': a1.act(o1['fighter_0'])}).info['hash']); o1 = m1.last_transition.observations
            h2.append(m2.step({'fighter_0': a2.act(o2['fighter_0'])}).info['hash']); o2 = m2.last_transition.observations
        assert h1 == h2 and m1.category == 'truncated' and len(h1) == 300


def test_two_external_models_on_two_connections(server):
    local = MatchSession(2, 6, agents=(ScriptedAgent(cadence=15), ScriptedAgent(cadence=22)), max_steps=600)
    local.reset(5)
    local_hashes = []
    while local.category == 'running':
        local.step(); local_hashes.append('%016x' % _core.hash_observation(local.native.observe()))
    with _client(server, name='left') as left, _client(server, name='right') as right:
        m_left = left.create_match(2, 6, controllers=('external', 'external'), claim=(True, False), max_steps=600)
        m_right = right.attach(m_left.id, m_left.side_tokens[1], name='right model')
        assert m_left.sides == (0,) and m_right.sides == (1,)
        obs = m_left.reset(5)
        result = {}
        def run_right():
            agent = ScriptedAgent(cadence=22)
            observation = m_right.sync()['fighter_1']          # adopt the episode the owner started
            assert m_right.seeds['root'] == 5
            agent.reset(m_right.seeds['policies'][1], {})
            step = 0
            while not m_right.done:
                t = m_right.step({'fighter_1': agent.act(observation)})
                observation = t.observations['fighter_1']; step += 1
            result['steps'] = step
        thread = threading.Thread(target=run_right); thread.start()
        agent = ScriptedAgent(cadence=15); agent.reset(m_left.seeds['policies'][0], {})
        hashes = []
        while not m_left.done:
            t = m_left.step({'fighter_0': agent.act(obs['fighter_0'])}); obs = t.observations; hashes.append(t.info['hash'])
        thread.join(timeout=60)
        assert hashes == local_hashes and result['steps'] == len(hashes)
        with pytest.raises(ValueError, match='does not control'):
            m_left.step({'fighter_1': {}})


# ------------------------------------------------------------------ protocol robustness

def test_handshake_version_and_malformed_messages(server):
    sock, f, call = _raw(server)
    r = call({'id': 1, 'op': 'hello', 'protocol': 99})
    assert r['ok'] is False and r['error']['code'] == 'protocol_mismatch'
    assert f.readline() == b''                                  # server closed the connection
    sock.close()
    sock, f, call = _raw(server)
    assert call({'id': 1, 'op': 'create'})['error']['code'] == 'not_hello'
    sock.close()
    sock, f, call = _raw(server)
    assert call({'id': 1, 'op': 'hello', 'protocol': 1})['ok']
    assert call(b'{"id": 2, "op": \n')['error']['code'] == 'bad_json'
    assert call(b'[1,2,3]\n')['error']['code'] == 'bad_request'
    assert call({'id': 3, 'op': 'step', 'session': 'nope', 'step': 0, 'actions': {'0': {}}})['error']['code'] == 'unknown_session'
    assert call({'id': 4, 'op': 'load_file', 'path': '/etc/passwd'})['error']['code'] == 'unknown_op'
    r = call(b'{"id":5,"op":"ping","pad":"' + b'x' * (_core.LIVE_MAX_MESSAGE_BYTES + 100) + b'"}\n')
    assert r['error']['code'] == 'message_too_large'
    assert f.readline() == b''
    sock.close()


def test_invalid_actions_never_advance(server):
    with _client(server) as c:
        m = c.create_match(controllers=('external', 'native:Easy'))
        m.reset(3)
        before = m.observe()['hash']
        with pytest.raises(InvalidActionError):
            m.step({'fighter_0': [9, 9, 9, 9, 9]})                # rejected by the client-side schema check
        bad = {'moveDir': 0.5, 'fastStep': 2, 'guard': False, 'slip': False, 'duck': False,
               'hasAttack': False, 'attack': 0, 'special': False}
        with pytest.raises(ProtocolError) as e:
            c.request('step', session=m.id, step=0, actions={'0': bad})
        assert e.value.code == 'invalid_action'
        with pytest.raises(ProtocolError) as e:
            c.request('step', session=m.id, step=0, actions={'1': {**bad, 'fastStep': False}})
        assert e.value.code == 'not_external'
        state = m.observe()
        assert state['hash'] == before and state['step'] == 0


def test_stale_duplicate_and_future_steps(server):
    with _client(server) as c:
        m = c.create_match(controllers=('external', 'native:Easy'))
        m.reset(11)
        t1 = m.step({'fighter_0': {'moveDir': 1}})
        again = m.retry_last()                                     # a network retry of step 0
        assert again is t1 and m.observe()['step'] == 1
        raw = c.request('step', **m._last_request)
        assert raw['replayed'] is True and raw['transition']['step'] == 1
        with pytest.raises(ProtocolError) as e:
            c.request('step', session=m.id, step=0, actions={'0': raw['transition']['commands'][1]})
        assert e.value.code in ('stale_step',)
        with pytest.raises(ProtocolError) as e:
            c.request('step', session=m.id, step=7, actions={'0': raw['transition']['commands'][0]})
        assert e.value.code == 'future_step'
        assert m.observe()['step'] == 1


def test_concurrent_control_is_refused(server):
    with _client(server) as a, _client(server) as b:
        m = a.create_match()
        with pytest.raises(ProtocolError) as e:
            b.attach(m.id, m.side_tokens[0])
        assert e.value.code == 'side_in_use'
        with pytest.raises(ProtocolError) as e:
            b.attach(m.id, 'f' * 32)
        assert e.value.code == 'unauthorized'
        m.reset(1)
        with pytest.raises(ProtocolError) as e:
            b.request('step', session=m.id, step=0, actions={'0': {'moveDir': 0.0, 'fastStep': False, 'guard': False,
                      'slip': False, 'duck': False, 'hasAttack': False, 'attack': 0, 'special': False}})
        assert e.value.code == 'unauthorized'
        with pytest.raises(ProtocolError) as e:
            b.request('reset', session=m.id, seed=1)
        assert e.value.code == 'unauthorized'


def test_terminal_session_and_pause(server):
    with _client(server) as c:
        m = c.create_match(controllers=('external', 'native:Easy'), max_steps=2)
        m.reset(0)
        m.step({'fighter_0': {}}); t = m.step({'fighter_0': {}})
        assert t.truncated and not t.terminated and m.category == 'truncated'
        with pytest.raises(RuntimeError, match='over'):
            m.step({'fighter_0': {}})
        with pytest.raises(ProtocolError) as e:
            c.request('step', session=m.id, step=2, actions={'0': t.info['commands'][0]})
        assert e.value.code == 'episode_over'
        m.reset(0)
        m.pause()
        with pytest.raises(ProtocolError) as e:
            m.step({'fighter_0': {}})
        assert e.value.code == 'paused'
        m.resume(); m.step({'fighter_0': {}})
        assert m.step_index == 1


def test_disconnect_reattach_and_failure_without_substitution(server):
    a = _client(server)
    m = a.create_match(controllers=('external', 'native:Hard'))
    m.reset(9); m.step({'fighter_0': {}})
    token = m.owner_token
    a.close()                                                      # controller lost mid-episode
    time.sleep(0.3)
    with _client(server) as b:
        s = [x for x in b.sessions() if x['session'] == m.id][0]
        assert s['step'] == 1 and s['attached'] == [False, True]   # nothing advanced, no stand-in policy
        m2 = b.attach(m.id, token)
        assert m2.owner and m2.sides == (0,)
        state = m2.observe()
        assert state['step'] == 1 and state['category'] == 'running'
    with _client(server) as c:
        m3 = c.create_match()
    time.sleep(3.0)                                                # reattach timeout 2 s: session fails and is removed
    with _client(server) as d:
        assert m3.id not in [x['session'] for x in d.sessions()]


def test_action_timeout_fails_the_waiting_step(tmp_path):
    with LocalServer(port=0, action_timeout=0.5) as s, _client(s) as a, _client(s) as b:
        m = a.create_match(claim=(True, False))
        b.attach(m.id, m.side_tokens[1])
        m.reset(1)
        with pytest.raises(ProtocolError) as e:
            m.step({'fighter_0': {}}, timeout=10)                  # side 1 never answers
        assert e.value.code == 'session_failed' and 'action_timeout' in e.value.message


def test_client_timeout_does_not_advance(server):
    with _client(server) as a, _client(server) as b:
        m = a.create_match(claim=(True, False))
        b.attach(m.id, m.side_tokens[1])
        m.reset(1)
        with pytest.raises(TimeoutError):
            m.step({'fighter_0': {}}, timeout=0.3)
        assert b.request('observe', session=m.id)['step'] == 0


def test_server_shutdown_is_reported_and_traces_are_saved(tmp_path):
    traces = tmp_path / 'live_traces'
    s = LocalServer(port=0, trace_dir=str(traces))
    c = _client(s)
    m = c.create_match(controllers=('external', 'native:Normal'), record=True)
    m.reset(4)
    for _ in range(50): m.step({'fighter_0': {'moveDir': 1}})
    s.close()                                                     # e.g. the viewer window was closed
    with pytest.raises((ConnectionError, OSError)):
        m.step({'fighter_0': {}})
    c.close()
    saved = sorted(traces.glob('*.ufctrace'))
    assert len(saved) == 1
    result = _core.replay_and_verify(str(saved[0]))
    assert result['verified'] and result['steps'] == result['step_count'] == 50


def test_non_loopback_bind_is_refused():
    with pytest.raises(ValueError):
        _core.LiveServer('0.0.0.0', 0)
    with pytest.raises(ValueError):
        _core.LiveServer('192.168.1.10', 0)


def test_recording_matches_local_trace_and_replays(server, tmp_path):
    with _client(server) as c:
        live = _live_match(c, 21, record=True, max_steps=900)
        assert live['trace']
    trace = Path(server.server and str(tmp_path / 'traces')) / live['trace']
    assert _core.replay_and_verify(str(trace))['verified']
    # the same match recorded through MatchSession has the same command and hash lines
    session = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Hard')), max_steps=900)
    session.reset(21); session.native.start_recording('local', '{}')
    while session.category == 'running': session.step()
    local_path = tmp_path / 'local.ufctrace'; session.native.save_trace(str(local_path))
    body = lambda p: p.read_bytes().split(b'\n---\n', 1)[1]
    assert body(trace) == body(local_path)
    tool = os.environ.get('UFC_TRACE_VERIFY')                    # direct C++ replay, no Python involved
    if tool:
        out = json.loads(subprocess.run([tool, str(trace)], capture_output=True, text=True, check=True).stdout)
        assert out['verified'] and out['final_hash'] == '%016x' % live['hashes'][-1]


def test_play_live_match_helper(server):
    with _client(server) as c:
        m = c.create_match(1, 4, controllers=('external', 'native:Easy'), max_steps=500)
        summary = play_live_match(m, {'fighter_0': ScriptedAgent()}, seed=0)
        assert summary['steps'] == m.step_index and summary['category'] in ('natural', 'truncated')
        assert summary['seeds']['root'] == 0


def test_server_cli_starts_and_reports_port(tmp_path):
    proc = subprocess.Popen([sys.executable, '-m', 'ufc_env.server', '--port', '0'], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)
    try:
        line = proc.stdout.readline()
        assert 'listening on 127.0.0.1:' in line
        port = int(line.split('127.0.0.1:')[1].split()[0])
        # 2.4.0 speaks protocol 2 by default and still accepts protocol-1 clients (Legacy sessions)
        with SimulationClient(port=port, timeout=10) as c:
            assert c.server_info['protocol'] == 2 and c.server_info['engine_version'] == _core.ENGINE_VERSION
            assert c.server_info['schemas'] == {'legacy': 1, 'advanced': 2}
        with SimulationClient(port=port, timeout=10, protocol=1) as c:
            assert c.server_info['protocol'] == 1 and 'schemas' not in c.server_info
    finally:
        proc.terminate(); proc.wait(timeout=10)
        proc.stdout.close(); proc.stderr.close()
    bad = subprocess.run([sys.executable, '-m', 'ufc_env.server', '--host', '0.0.0.0', '--port', '0'],
                         capture_output=True, text=True, timeout=30)
    assert bad.returncode == 2 and 'loopback' in bad.stderr


# ------------------------------------------------------------------ review findings (2.3.0)

def test_rejected_attach_changes_nothing(server):
    with _client(server) as a, _client(server) as b, _client(server) as c:
        m = a.create_match(claim=(True, False))
        with pytest.raises(ProtocolError) as e:
            b.request('attach', session=m.id, token=m.side_tokens[1], name=123)
        assert e.value.code == 'bad_request'
        assert [x for x in a.sessions() if x['session'] == m.id][0]['attached'] == [True, False]
        assert c.attach(m.id, m.side_tokens[1]).sides == (1,)          # still free for a valid attach


def test_owner_reattach_keeps_other_clients_side(server):
    a = _client(server)
    m = a.create_match(claim=(True, False))
    with _client(server) as b:
        mb = b.attach(m.id, m.side_tokens[1])
        owner_token = m.owner_token
        a.close(); time.sleep(0.3)
        with _client(server) as a2:
            again = a2.attach(m.id, owner_token)
            assert again.owner and again.sides == (0,)                   # side 1 stays with b
            again.reset(3)
            assert mb.sync() is not None and mb.seeds['root'] == 3
            done = {}
            t = threading.Thread(target=lambda: done.setdefault('b', mb.step({'fighter_1': {}})))
            t.start(); again.step({'fighter_0': {}}); t.join(timeout=20)
            assert done['b'].info['step'] == 1


def test_native_only_sessions_are_refused(server):
    with _client(server) as c:
        with pytest.raises(ProtocolError) as e:
            c.create_match(controllers=('native:Easy', 'native:Hard'))
        assert e.value.code == 'bad_request'


def test_disconnected_submitter_does_not_trigger_action_timeout():
    with LocalServer(port=0, action_timeout=0.5, reattach_timeout=30) as s:
        a, b = _client(s), _client(s)
        m = a.create_match(claim=(True, False))
        mb = b.attach(m.id, m.side_tokens[1])
        m.reset(1); mb.sync()
        b._send({'id': 99, 'op': 'step', 'session': m.id, 'step': 0,
                                  'actions': {'1': {'moveDir': 0.0, 'fastStep': False, 'guard': False, 'slip': False,
                                                    'duck': False, 'hasAttack': False, 'attack': 0, 'special': False}}})
        time.sleep(0.2); b.close()                                         # submitted, then dropped
        time.sleep(1.2)                                                    # longer than the action timeout
        state = a.request('observe', session=m.id)
        assert state['category'] == 'running' and state['step'] == 0       # no failure, nothing applied
        a.close()


def test_retry_of_another_sides_step_is_unauthorized(server):
    with _client(server) as a, _client(server) as b:
        m = a.create_match(controllers=('external', 'native:Easy'))
        m.reset(2); m.step({'fighter_0': {}})
        with pytest.raises(ProtocolError) as e:
            b.request('step', **m._last_request)
        assert e.value.code == 'unauthorized'
