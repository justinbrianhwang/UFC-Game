"""Regression tests for the 2.2.2 stabilization work: PettingZoo seeded resets, stable trace
selectors / plan / init, checkpoint content identity, result export, device contract, workers."""
import hashlib
import json
import os
from pathlib import Path
import sys

import pytest

from ufc_env import _core
from ufc_env.evaluation import (gameplay_identity, main as eval_main, plan, resolve_trace_selection,
                                run_evaluation, schedule, schedule_with_report, summarize, write_starter_config,
                                load_config, STARTER_CONFIG)
from ufc_env.pettingzoo_env import UFCParallelEnv


# ------------------------------------------------------------------ PettingZoo seeded resets

def _pz_sequence(env, first_seed, episodes, reseed_at=None, steps=3):
    out = []
    for e in range(episodes):
        if e == 0 or e == reseed_at:
            obs, infos = env.reset(seed=first_seed)
        else:
            obs, infos = env.reset()
        seeds = infos['fighter_0']['seeds']
        assert infos['fighter_1']['seeds'] == seeds
        trajectory = []
        while env.agents:
            obs, rewards, term, trunc, infos = env.step({a: env.action_space(a).sample() for a in env.agents})
            trajectory.append(_core.hash_observation(env.session.native.observe()))
        out.append((seeds['root'], seeds['episode_seed_source'], tuple(seeds['policies']), tuple(trajectory)))
    return out


def _pz():
    return UFCParallelEnv(max_steps=3)


def test_pettingzoo_equal_seeds_equal_sequences_and_advancing():
    a, b = _pz_sequence(_pz(), 123, 4), _pz_sequence(_pz(), 123, 4)
    assert a == b
    assert a[0][0] == 123 and a[0][1] == 'explicit'
    assert [x[1] for x in a[1:]] == ['wrapper_rng'] * 3
    assert len({x[0] for x in a}) == 4                    # never reset back to a fixed seed


def test_pettingzoo_seed_zero_and_different_seeds():
    a, b = _pz_sequence(_pz(), 0, 3), _pz_sequence(_pz(), 0, 3)
    assert a == b and a[0][0] == 0 and len({x[0] for x in a}) == 3
    assert [x[0] for x in _pz_sequence(_pz(), 1, 3)][1:] != [x[0] for x in a][1:]


def test_pettingzoo_reseeding_restarts_the_sequence():
    env = _pz()
    run = _pz_sequence(env, 77, 4, reseed_at=2)           # 77, auto, 77, auto
    assert run[2] == run[0] and run[3] == run[1]
    assert _pz_sequence(env, 77, 2) == run[:2]            # an explicit seed later restarts it again


def test_pettingzoo_interleaved_instances_do_not_share_rng():
    reference = [x[0] for x in _pz_sequence(_pz(), 9, 4)]
    e1, e2 = _pz(), _pz()
    e1.reset(seed=9); e2.reset(seed=9)
    roots1, roots2 = [9], [9]
    for _ in range(3):                                     # alternate the two environments
        roots1.append(e1.reset()[1]['fighter_0']['seeds']['root'])
        roots2.append(e2.reset()[1]['fighter_0']['seeds']['root'])
        e2.reset()                                         # an extra reset of e2 must not move e1
        roots2.append(None)
    assert roots1 == reference
    assert [r for r in roots2 if r is not None][:2] == reference[:2]


def test_pettingzoo_unseeded_instance_uses_entropy_once():
    a, b = _pz(), _pz()
    ra, rb = a.reset()[1]['fighter_0']['seeds'], b.reset()[1]['fighter_0']['seeds']
    assert ra['episode_seed_source'] == 'wrapper_rng' and ra['root'] != rb['root']


def test_pettingzoo_official_checks():
    from pettingzoo.test import parallel_api_test, parallel_seed_test
    env = _pz(); parallel_api_test(env, num_cycles=20); env.close()
    import inspect                                         # num_cycles exists from PettingZoo 1.25 on
    kwargs = {'num_cycles': 20} if 'num_cycles' in inspect.signature(parallel_seed_test).parameters else {}
    parallel_seed_test(lambda: UFCParallelEnv(max_steps=20), **kwargs)


def test_matchsession_reset_none_contract_unchanged():
    from ufc_env.core import MatchSession
    a, b = MatchSession(max_steps=2), MatchSession(max_steps=2)
    a.reset(None); b.reset(None)
    assert a.seeds['root'] != b.seeds['root']             # still a new random match each time


# ------------------------------------------------------------------ plan / selectors / init

def _config(**extra):
    c = {'agents': {'a': {'class': 'ufc_env.agents:NoopAgent'}, 'b': {'class': 'ufc_env.agents:ScriptedAgent'}},
         'matchups': [{'agent_a': 'a', 'agent_b': 'b', 'fighters_a': [0, 3], 'fighters_b': [0, 3]}],
         'seeds': [1, 2], 'side_swap': True, 'max_steps': 5}
    c.update(extra); return c


def test_gameplay_selector_survives_renumbering():
    base = _config()
    target = schedule(base)[5]
    # prepend another matchup: every match id moves, the gameplay id does not
    shifted = _config(matchups=[{'agent_a': 'b', 'agent_b': 'a', 'fighters_a': [1], 'fighters_b': [2]}] + base['matchups'])
    moved = next(j for j in schedule(shifted) if j['gameplay_id'] == target['gameplay_id'])
    assert moved['id'] != target['id']
    shifted['record_traces'] = ['gameplay:' + target['gameplay_id'][:12]]
    assert resolve_trace_selection(shifted, schedule(shifted)) == {moved['id']}
    shifted['record_traces'] = ['gameplay:' + target['gameplay_id']]
    assert resolve_trace_selection(shifted, schedule(shifted)) == {moved['id']}


def test_legacy_selectors_still_work_and_errors_are_clear():
    c = _config(record_traces='all'); assert len(resolve_trace_selection(c, schedule(c))) == len(schedule(c))
    c = _config(record_traces='none'); assert resolve_trace_selection(c, schedule(c)) == set()
    c = _config(record_traces=['m000001']); assert resolve_trace_selection(c, schedule(c)) == {'m000001'}
    for bad, message in ((['m999999'], 'unknown match id'), (['gameplay:0123'], 'at least 8'),
                         (['gameplay:zzzzzzzzzz'], 'at least 8'), (['gameplay:00000000000000'], 'no scheduled match'),
                         ('some', 'record_traces must be')):
        with pytest.raises(ValueError, match=message):
            schedule(_config(record_traces=bad))


def test_plan_uses_the_run_schedule(tmp_path):
    c = _config(record_traces=None)
    c.pop('record_traces')
    jobs = schedule(c)
    c['record_traces'] = ['gameplay:' + jobs[3]['gameplay_id'][:10]]
    p = plan(c)
    assert [j['id'] for j in p['jobs']] == [j['id'] for j in schedule(c)]
    assert [j['gameplay_id'] for j in p['jobs']] == [j['gameplay_id'] for j in jobs]
    assert p['record_traces'] == ['m000003']
    run_evaluation(c, tmp_path / 'run')
    rows = [json.loads(l) for l in (tmp_path / 'run' / 'matches.jsonl').read_text().splitlines()]
    assert [r['gameplay_id'] for r in rows] == [j['gameplay_id'] for j in p['jobs']]
    assert [r['id'] for r in rows if r['trace']] == ['m000003']


def test_plan_reports_timing_repeats_and_pairs():
    c = _config(fighter_swap=True, duplicates='keep_for_timing')
    p = plan(c)
    assert p['matches'] == 24 and p['statistical_matches'] == 16 and len(p['duplicates']) == 8
    c['record_traces'] = ['gameplay:' + next(j for j in p['jobs'] if j['duplicate_of'])['gameplay_id'][:16]]
    selected = resolve_trace_selection(c, schedule(c))
    assert all(not next(j for j in schedule(c) if j['id'] == s).get('duplicate_of') for s in selected)


def test_init_writes_a_valid_config_outside_the_repository(tmp_path, capsys):
    target = tmp_path / 'cfg' / 'starter.toml'
    assert eval_main(['init', '--out', str(target)]) == 0
    assert target.read_text(encoding='utf-8') == STARTER_CONFIG
    assert eval_main(['init', '--out', str(target)]) == 2      # no silent overwrite
    assert 'exists' in capsys.readouterr().err
    config = load_config(target)
    jobs, duplicates = schedule_with_report(config)
    assert len(jobs) == 4 and not duplicates
    assert eval_main(['plan', str(target)]) == 0
    assert 'gameplay:' in capsys.readouterr().out


# ------------------------------------------------------------------ checkpoint identity

def test_checkpoint_identity_uses_content_not_location(tmp_path):
    data = b'weights'
    (tmp_path / 'one').mkdir(); (tmp_path / 'two').mkdir()
    for d in ('one', 'two'): (tmp_path / d / 'model.zip').write_bytes(data)
    (tmp_path / 'other.zip').write_bytes(b'different')
    job = schedule(_config())[0]
    def ident(path):
        c = _config(); c['agents']['a'] = {'class': 'ufc_env.agents:SB3PolicyAgent', 'checkpoint': str(path)}
        return gameplay_identity(c, job)
    assert ident(tmp_path / 'one' / 'model.zip') == ident(tmp_path / 'two' / 'model.zip')
    assert ident(tmp_path / 'one' / 'model.zip') != ident(tmp_path / 'other.zip')
    # specs without files keep their 2.2.1 identity: the function only rewrites file references
    from ufc_env.evaluation import policy_identity
    spec = {'class': 'ufc_env.agents:ScriptedAgent', 'kwargs': {'cadence': 9}}
    assert policy_identity(spec) is spec


# ------------------------------------------------------------------ export

def _tree_hashes(root):
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(root.rglob('*')) if p.is_file()}


PRIVATE = 'C:\\Users\\Private Person\\Research Data\\secret_model.zip'


def test_export_removes_paths_and_keeps_results(tmp_path):
    run = tmp_path / 'run'
    c = _config(record_traces='all', notes=PRIVATE, posix_note='/home/private/work/model.zip')
    source = f'notes = "{PRIVATE.replace(chr(92), chr(92) * 2)}"\n# see /home/private/work/model.zip\n'
    run_evaluation(c, run, config_source=source)
    (run / 'model.zip').write_bytes(b'not shared')
    (run / 'notes.bin').write_bytes(b'\x00\x01')
    (run / 'readme.weird').write_text('unknown format', encoding='utf-8')
    before = _tree_hashes(run)
    share = tmp_path / 'share'
    assert eval_main(['export', str(run), '--out', str(share)]) == 0
    assert _tree_hashes(run) == before                                    # source untouched
    report = json.loads((share / 'export_report.json').read_text())
    assert report['ok'] and report['traces_verified'] == f'{len(schedule(c))}/{len(schedule(c))}'
    excluded = {e['path']: e['reason'] for e in report['excluded']}
    assert set(excluded) == {'model.zip', 'notes.bin', 'readme.weird'}
    assert not (share / 'model.zip').exists() and not (share / 'readme.weird').exists()
    blob = b''.join(p.read_bytes() for p in share.rglob('*') if p.is_file()).decode('utf-8', 'replace')
    for secret in ('Private Person', 'private/work', str(tmp_path), str(tmp_path).replace('\\', '/'),
                   json.dumps(str(tmp_path))[1:-1]):
        assert secret not in blob
    assert 'Private Person' not in json.dumps(report)                     # no mapping to originals
    # statistics and relations are preserved: summarising the copy reproduces the original summary
    original = json.loads((run / 'summary.json').read_text())
    copy_dir = tmp_path / 'recheck'; copy_dir.mkdir()
    (copy_dir / 'matches.jsonl').write_bytes((share / 'matches.jsonl').read_bytes())
    assert summarize(copy_dir) == original
    rows = [json.loads(l) for l in (share / 'matches.jsonl').read_text().splitlines()]
    orig = [json.loads(l) for l in (run / 'matches.jsonl').read_text().splitlines()]
    assert rows == orig                                                   # rows had no paths
    manifest = json.loads((share / 'manifest.json').read_text())
    assert manifest['config']['notes'] == '<local-path-1>' and manifest['config']['posix_note'] == '<local-path-2>'
    assert manifest['schedule'] == json.loads((run / 'manifest.json').read_text())['schedule']
    # trace bodies are byte-identical and every exported trace verifies
    for t in report['traces']:
        assert t['verified'] and t['body_identical']
        a, b = (run / t['path']).read_bytes(), (share / t['path']).read_bytes()
        assert a[a.index(b'\n---\n'):] == b[b.index(b'\n---\n'):]
    with pytest.raises(FileExistsError):
        from ufc_env.export import export_run
        export_run(run, share)
    with pytest.raises(ValueError):
        export_run(run, run / 'inside')


@pytest.mark.parametrize('build_id', [
    'GCC-14.2.1 20250110 (Red Hat 14.2.1-11)/Linux/c61b560',     # manylinux_2_28 toolchain
    'Clang-15.0.0 (clang-1500.3.9.4)/macOS/c61b560',              # Apple clang
    'Clang-18.1.3 (https://github.com/llvm/llvm-project.git abc)/Linux/c61b560',
    'GCC-13.3.0/Linux/c61b560', 'MSVC-1950/Windows/c61b560', _core.build_id()])
def test_export_keeps_build_ids_but_removes_real_paths(tmp_path, build_id):
    from ufc_env.export import PathScrubber
    scrub = PathScrubber(tmp_path / 'run')
    assert scrub.text(build_id) == build_id
    text = f'{build_id} (loaded /home/someone/models/a.zip)'
    assert scrub.text(text) == f'{build_id} (loaded <local-path-1>)'


def test_export_does_not_follow_symlinks(tmp_path):
    run = tmp_path / 'run'; run_evaluation(_config(), run)
    outside = tmp_path / 'outside.json'; outside.write_text('{"secret": 1}')
    try:
        os.symlink(outside, run / 'link.json'); os.symlink(tmp_path, run / 'linkdir', target_is_directory=True)
    except (OSError, NotImplementedError):
        pytest.skip('symbolic links are not permitted for this user on this system')
    from ufc_env.export import export_run
    report = export_run(run, tmp_path / 'share')
    assert {e['path'] for e in report['excluded']} >= {'link.json', 'linkdir'}
    assert not (tmp_path / 'share' / 'link.json').exists()


# ------------------------------------------------------------------ device contract

def test_device_strings_are_validated():
    from ufc_env.devices import parse_device
    assert parse_device('cpu') == ('cpu', None) and parse_device('cuda:1') == ('cuda', 1)
    for bad in ('auto', 'gpu', 'cpu:0', 'cuda:-1', 'mps', '', 'cuda:x'):
        with pytest.raises(ValueError): parse_device(bad)


def test_cuda_request_without_cuda_fails_instead_of_falling_back():
    torch = pytest.importorskip('torch')
    from ufc_env.devices import DeviceUnavailable, resolve_device
    assert resolve_device('cpu') == 'cpu'
    if torch.cuda.is_available():
        assert resolve_device('cuda').startswith('cuda:')
        with pytest.raises(DeviceUnavailable): resolve_device(f'cuda:{torch.cuda.device_count()}')
    else:
        for spec in ('cuda', 'cuda:0'):
            with pytest.raises(DeviceUnavailable, match='no automatic fallback'): resolve_device(spec)


# ------------------------------------------------------------------ workers

def test_parallel_workers_reproduce_serial_rows(tmp_path):
    c = _config(record_traces='all', max_steps=40)
    run_evaluation(c, tmp_path / 'serial', workers=1)
    manifest = run_evaluation(c, tmp_path / 'parallel', workers=2)
    assert manifest['status'] == 'complete' and manifest['workers'] == 2
    timing = ('latency_a', 'latency_b')
    def rows(d):
        return [{k: v for k, v in json.loads(l).items() if k not in timing}
                for l in (tmp_path / d / 'matches.jsonl').read_text().splitlines()]
    assert rows('serial') == rows('parallel')
    for r in rows('parallel'):
        assert _core.replay_and_verify(str(tmp_path / 'parallel' / r['trace']))['verified']
    s, p = summarize(tmp_path / 'serial'), summarize(tmp_path / 'parallel')
    for key in ('matches', 'categories', 'side_swapped_pairs', 'finish_methods'):
        assert s[key] == p[key]


def test_worker_count_is_bounded():
    with pytest.raises(ValueError): run_evaluation(_config(), 'unused', workers=0)
    with pytest.raises(ValueError): run_evaluation(_config(), 'unused', workers=(os.cpu_count() or 1) + 1)
