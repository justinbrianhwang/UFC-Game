"""Edge cases of the live server: lost replies, conflicts, limits, floods, trace files and token exposure.

Real loopback sockets; the server runs in a background thread (``LocalServer``) or as the ``ufc-server``
process. Complements test_live.py.
"""
import json
import socket
import subprocess
import sys
import threading
import time

import pytest

from ufc_env import _core
from ufc_env.client import ProtocolError, SimulationClient
from ufc_env.server import LocalServer

NOOP = {'moveDir': 0.0, 'fastStep': False, 'guard': False, 'slip': False, 'duck': False,
        'hasAttack': False, 'attack': 0, 'special': False}
JAB = {**NOOP, 'hasAttack': True, 'attack': 0}
FORWARD = {**NOOP, 'moveDir': 1.0}


def _client(server, **kw):
    return SimulationClient(server.host, server.port, timeout=20, **kw)


def _raw(server, hello=True):
    sock = socket.create_connection((server.host, server.port), timeout=10)
    f = sock.makefile('rwb')
    def call(obj_or_bytes):
        f.write(obj_or_bytes if isinstance(obj_or_bytes, bytes) else json.dumps(obj_or_bytes).encode() + b'\n'); f.flush()
        line = f.readline()
        return json.loads(line) if line else None
    if hello:
        assert call({'id': 0, 'op': 'hello', 'protocol': 1})['ok']
    return sock, f, call


@pytest.fixture
def server(tmp_path):
    with LocalServer(port=0, trace_dir=str(tmp_path / 'traces'), reattach_timeout=2.0) as s:
        yield s


# ------------------------------------------------------------------ lost replies and retries

def test_reply_lost_after_processing_then_resent_on_a_new_connection(server):
    a = _client(server)
    m = a.create_match(controllers=('external', 'native:Easy'))
    m.reset(5)
    a._send({'id': 50, 'op': 'step', 'session': m.id, 'step': 0, 'actions': {'0': FORWARD}})
    time.sleep(0.3)                                    # processed by the server; the reply is never read
    owner = m.owner_token
    a.close()
    time.sleep(0.2)
    with _client(server) as b:
        again = b.attach(m.id, owner)
        assert again.observe()['step'] == 1              # applied exactly once
        r = b.request('step', session=m.id, step=0, actions={'0': FORWARD})
        assert r['replayed'] is True and r['transition']['step'] == 1
        assert r['transition']['commands'][0] == FORWARD
        assert again.observe()['step'] == 1              # the resend did not apply it again
        with pytest.raises(ProtocolError) as e:          # the same step number with another action
            b.request('step', session=m.id, step=0, actions={'0': JAB})
        assert e.value.code == 'stale_step'
        assert again.observe()['step'] == 1


def test_same_step_with_a_different_action_while_waiting_is_a_conflict(server):
    with _client(server) as a, _client(server) as b:
        m = a.create_match(claim=(True, False))
        mb = b.attach(m.id, m.side_tokens[1])
        m.reset(8); mb.sync()
        a._send({'id': 70, 'op': 'step', 'session': m.id, 'step': 0, 'actions': {'0': FORWARD}})
        time.sleep(0.2)                                  # side 0 waits for side 1
        with pytest.raises(ProtocolError) as e:
            a.request('step', session=m.id, step=0, actions={'0': JAB})
        assert e.value.code == 'conflict'
        t = b.request('step', session=m.id, step=0, actions={'1': NOOP})
        assert t['transition']['commands'][0] == FORWARD   # the first submission was applied, once
        assert b.request('observe', session=m.id)['step'] == 1


def test_simultaneous_submissions_from_two_clients_stay_in_lockstep(server):
    steps = 300
    with _client(server) as a, _client(server) as b:
        m = a.create_match(claim=(True, False))
        mb = b.attach(m.id, m.side_tokens[1])
        m.reset(31); mb.sync()
        seen = {0: [], 1: []}
        barrier = threading.Barrier(2)
        def drive(match, key, side, actions):
            for i in range(steps):
                barrier.wait(timeout=20)                 # both submit at the same moment
                t = match.step({key: actions[i % len(actions)]})
                seen[side].append((t.info['step'], t.info['hash']))
        ta = threading.Thread(target=drive, args=(m, 'fighter_0', 0, [FORWARD, JAB, NOOP]))
        tb = threading.Thread(target=drive, args=(mb, 'fighter_1', 1, [JAB, NOOP]))
        ta.start(); tb.start(); ta.join(60); tb.join(60)
        assert seen[0] == seen[1] and [s for s, _ in seen[0]] == list(range(1, steps + 1))


# ------------------------------------------------------------------ ownership and tokens

def test_expired_and_foreign_tokens_are_rejected(server):
    with _client(server) as a, _client(server) as b:
        m1 = a.create_match(); m2 = a.create_match()
        with pytest.raises(ProtocolError) as e:          # a token of another session
            b.attach(m2.id, m1.owner_token)
        assert e.value.code == 'unauthorized'
        old_owner, old_side, old_id = m1.owner_token, m1.side_tokens[0], m1.id
        m1.close()
        for token in (old_owner, old_side):               # the session is gone: its tokens are dead
            with pytest.raises(ProtocolError) as e:
                b.attach(old_id, token)
            assert e.value.code == 'unknown_session'
    c = _client(server)
    m3 = c.create_match()
    token, sid = m3.owner_token, m3.id
    c.close()
    time.sleep(3.0)                                       # reattach timeout (2 s) removes the session
    with _client(server) as d:
        with pytest.raises(ProtocolError) as e:
            d.attach(sid, token)
        assert e.value.code == 'unknown_session'
        n = d.create_match()                              # ids are never reused for a new session
        assert n.id not in (old_id, sid)


def test_error_messages_never_echo_tokens(server):
    with _client(server) as a, _client(server) as b:
        m = a.create_match()
        guess = 'abcdef0123456789' * 2
        for token in (guess, m.side_tokens[0]):
            with pytest.raises(ProtocolError) as e:
                b.attach(m.id, token)
            assert token not in e.value.message and token not in str(e.value)
        listing = json.dumps(b.sessions())
        assert m.owner_token not in listing and all(t not in listing for t in m.side_tokens if t)
        state = json.dumps(b.request('observe', session=m.id))
        assert m.owner_token not in state


def test_tokens_are_not_in_logs_traces_or_exports(tmp_path):
    traces = tmp_path / 'traces'
    proc = subprocess.Popen([sys.executable, '-m', 'ufc_env.server', '--port', '0', '--trace-dir', str(traces)],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        line = proc.stdout.readline()
        port = int(line.split('127.0.0.1:')[1].split()[0])
        with SimulationClient(port=port, timeout=20) as c:
            m = c.create_match(controllers=('external', 'native:Normal'), record=True, max_steps=120)
            tokens = [m.owner_token] + [t for t in m.side_tokens if t]
            m.reset(2)
            while not m.done: m.step({'fighter_0': JAB})
            m.save_trace(); m.close()
    finally:
        proc.terminate(); out, err = proc.communicate(timeout=20)
    logs = line + out + err
    files = sorted(traces.glob('*.ufctrace'))
    assert files and _core.replay_and_verify(str(files[0]))['verified']
    blobs = [logs] + [p.read_text(encoding='utf-8') for p in files]
    from ufc_env.export import export_run
    run = tmp_path / 'run'; (run / 'traces').mkdir(parents=True)
    for p in files: (run / 'traces' / p.name).write_bytes(p.read_bytes())
    (run / 'manifest.json').write_text(json.dumps({'status': 'complete', 'live_traces': [p.name for p in files]}),
                                       encoding='utf-8')
    export_run(run, tmp_path / 'shared')
    blobs += [p.read_text(encoding='utf-8', errors='replace') for p in (tmp_path / 'shared').rglob('*') if p.is_file()]
    for token in tokens:
        assert len(token) == 32 and all(token not in b for b in blobs)


# ------------------------------------------------------------------ limits and floods

def test_session_limit_and_release(tmp_path):
    with LocalServer(port=0, max_sessions=4) as s, _client(s) as c:
        made = [c.create_match() for _ in range(4)]
        with pytest.raises(ProtocolError) as e:
            c.create_match()
        assert e.value.code == 'limit'
        made[0].close()
        assert c.create_match().id not in [m.id for m in made]


def test_server_option_bounds():
    for bad in ({'max_connections': 0}, {'max_connections': 33}, {'max_sessions': 0}, {'max_sessions': 65}):
        with pytest.raises(ValueError):
            LocalServer(port=0, **bad)


def test_connection_flood_is_bounded_and_the_server_recovers(server):
    socks, accepted, refused = [], 0, 0
    try:
        for _ in range(60):
            s = socket.create_connection((server.host, server.port), timeout=10)
            socks.append(s)
        time.sleep(0.5)
        for s in socks:
            f = s.makefile('rwb')
            try:
                f.write(b'{"id":1,"op":"hello","protocol":1}\n'); f.flush()
                line = f.readline()
            except OSError:
                line = b''
            if line and json.loads(line).get('ok'):
                accepted += 1
            else:
                refused += 1                              # "limit" error, or closed without a reply
    finally:
        for s in socks: s.close()
    assert accepted == 16 and refused == 44
    time.sleep(0.5)
    with _client(server) as c:                            # all slots are free again
        m = c.create_match(controllers=('external', 'native:Easy'))
        m.reset(1); m.step({'fighter_0': NOOP})
        assert m.step_index == 1


def test_malformed_request_flood_does_not_disturb_other_clients(server):
    with _client(server) as good:
        m = good.create_match(controllers=('external', 'native:Easy'))
        m.reset(4)
        sock, f, call = _raw(server)
        bad_lines = [b'{"id": 1, "op": \n', b'[1,2]\n', b'"text"\n', b'{"id":2,"op":"nope"}\n',
                     b'{"id":3,"op":"step","session":"s1","step":"x","actions":{}}\n',
                     b'{"id":4,"op":"attach","session":"s1","token":"' + b'0' * 32 + b'"}\n',
                     b'{"id":5,"op":"create","fighter_a":-7}\n', b'{' * 40 + b'\n']
        codes = {}
        for i in range(5000):
            r = call(bad_lines[i % len(bad_lines)])
            assert r is not None and r['ok'] is False
            codes[r['error']['code']] = codes.get(r['error']['code'], 0) + 1
            if i % 500 == 0:                             # the well-behaved client keeps playing
                m.step({'fighter_0': FORWARD})
        assert m.observe()['step'] == 10
        assert set(codes) <= {'bad_json', 'bad_request', 'unknown_op', 'unauthorized', 'unknown_session', 'not_owner'}
        sock.close()


# ------------------------------------------------------------------ trace files

def test_traces_never_overwrite_existing_files_and_keep_late_steps(tmp_path):
    traces = tmp_path / 'traces'
    names = []
    for run in range(2):                                  # two servers, same directory, ids restart at s1
        with LocalServer(port=0, trace_dir=str(traces)) as s, _client(s) as c:
            m = c.create_match(controllers=('external', 'native:Easy'), record=True)
            m.reset(run)
            for _ in range(40): m.step({'fighter_0': FORWARD})
            first = m.save_trace()                         # saved at step 40 ...
            for _ in range(25): m.step({'fighter_0': JAB})
            m.close()                                      # ... and again at close, into the same file
            names.append(first)
    files = sorted(traces.glob('*.ufctrace'))
    assert len(files) == 2 and names[0] != names[1]
    for p in files:
        result = _core.replay_and_verify(str(p))
        assert result['verified'] and result['step_count'] == 65
