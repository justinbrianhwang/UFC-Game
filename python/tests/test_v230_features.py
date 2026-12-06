"""2.3.0: vectorized environments, parallel worker robustness, model registry, dashboard, summaries."""
import json
import math
import multiprocessing
from pathlib import Path
import sys

import numpy as np
import pytest

from ufc_env import _core
from ufc_env.agents import ScriptedAgent
from ufc_env.evaluation import compute_summary, load_config, read_rows, run_evaluation, schedule, summarize
from ufc_env.gym_env import UFCGymEnv
from ufc_env.rewards import RewardConfig

sys.path.insert(0, str(Path(__file__).resolve().parent))      # faulty_agents for spawn workers


# ------------------------------------------------------------------ vectorized environments

REWARD = RewardConfig(damage_dealt=0.02, damage_taken=-0.01)
ATTACK = np.array([2, 0, 0, 2, 0])           # walk forward and throw crosses: produces damage and rewards


def _env():
    return UFCGymEnv(0, 1, opponent={'class': 'ufc_env.agents:ScriptedAgent'}, max_steps=600, reward_config=REWARD)


def _direct_episodes(seed, episodes):
    """Reference: one environment, sequential episodes, automatic (unseeded) resets after the first."""
    env = _env(); out = []
    for e in range(episodes):
        obs, info = env.reset(seed=seed) if e == 0 else env.reset()
        total, steps = 0.0, 0
        while True:
            obs, r, term, trunc, info = env.step(ATTACK)
            total += r; steps += 1
            if term or trunc:
                out.append({'seed': info['seeds']['root'], 'return': total, 'steps': steps, 'final': obs.copy(),
                            'terminated': term, 'truncated': trunc})
                break
    env.close()
    return out


def test_sync_vector_env_episodes_match_single_env_without_reward_duplication():
    import gymnasium as gym
    seeds = [100, 200]
    vec = gym.vector.SyncVectorEnv([_env, _env])
    obs, infos = vec.reset(seed=seeds)
    expected = [_direct_episodes(s, 3) for s in seeds]
    got = [[], []]; totals = [0.0, 0.0]; steps = [0, 0]; after_done = [False, False]
    episode_seeds = [[int(infos['seeds']['root'][i])] for i in range(2)] if 'seeds' in infos else [[], []]
    while min(len(g) for g in got) < 3:
        obs, rewards, term, trunc, infos = vec.step(np.stack([ATTACK, ATTACK]))
        for i in range(2):
            if after_done[i]:
                # NEXT_STEP autoreset: this step only reset env i; it must carry no reward and no done flag
                assert rewards[i] == 0.0 and not term[i] and not trunc[i]
                after_done[i] = False; totals[i] = 0.0; steps[i] = 0
                continue
            totals[i] += float(rewards[i]); steps[i] += 1
            if term[i] or trunc[i]:
                got[i].append({'return': totals[i], 'steps': steps[i], 'final': obs[i].copy(),
                               'terminated': bool(term[i]), 'truncated': bool(trunc[i])})
                after_done[i] = True
    vec.close()
    for i in range(2):
        for g, e in zip(got[i][:3], expected[i]):
            assert g['steps'] == e['steps'] and g['terminated'] == e['terminated'] and g['truncated'] == e['truncated']
            assert g['return'] == e['return']                     # exactly: no extra or duplicated reward
            assert np.array_equal(g['final'], e['final'])         # the true final observation of the episode
    # the two environments play different, independent episode streams
    assert [e['seed'] for e in expected[0]] != [e['seed'] for e in expected[1]]
    assert any(e['return'] != 0 for es in expected for e in es)


def test_episode_return_equals_reward_formula_on_final_stats():
    """Sum of step rewards == reward weights applied to the final statistics: separates float rounding
    (tiny differences) from a duplicated payment (differences of whole reward terms)."""
    env = _env(); env.reset(seed=5); total = 0.0; stamina0 = None
    while True:
        obs, r, term, trunc, info = env.step(ATTACK); total += r
        if term or trunc: break
    s = info['stats']; side = 0
    formula = (REWARD.damage_dealt * s[side]['damage_dealt'] + REWARD.damage_taken * s[side]['damage_taken'])
    if term: formula += REWARD.win if info['result']['winner'] == side else REWARD.loss if info['result']['winner'] == 1 else REWARD.draw
    assert math.isclose(total, formula, rel_tol=1e-9, abs_tol=1e-9)
    smallest_term = min(abs(REWARD.damage_dealt) * 1.0, abs(REWARD.damage_taken) * 1.0)
    assert abs(total - formula) < smallest_term / 1000              # far below one duplicated hit
    env.close()


# ------------------------------------------------------------------ parallel robustness

def _config(**extra):
    c = {'agents': {'a': {'class': 'ufc_env.agents:ScriptedAgent'}, 'b': {'class': 'ufc_env.agents:NoopAgent'}},
         'matchups': [{'agent_a': 'a', 'agent_b': 'b', 'fighters_a': [0, 2], 'fighters_b': [1]}],
         'seeds': [11, 12, 13, 14], 'side_swap': True, 'max_steps': 30}
    c.update(extra); return c


def test_worker_process_crash_fails_only_that_job(tmp_path):
    c = _config(); c['agents']['b'] = {'class': 'faulty_agents:ProcessKillerAgent', 'kwargs': {'target': 13}}
    manifest = run_evaluation(c, tmp_path / 'run', workers=2)
    rows, partial = read_rows(tmp_path / 'run')
    assert not partial and [r['id'] for r in rows] == [j['id'] for j in schedule(c)]    # complete, in order
    failed = [r for r in rows if r['category'] == 'failed']
    assert failed and all(r['root_seed'] == 13 for r in failed)
    assert all('Worker process terminated' in r['error'] for r in failed)
    assert all(r['category'] == 'truncated' for r in rows if r['root_seed'] != 13)
    assert manifest['status'] == 'failed'
    assert not multiprocessing.active_children()


@pytest.mark.parametrize('workers', [1, 2])
def test_interrupted_run_keeps_valid_rows_and_cleans_up(tmp_path, workers):
    c = _config(); c['agents']['b'] = {'class': 'faulty_agents:InterruptingAgent', 'kwargs': {'target': 13}}
    manifest = run_evaluation(c, tmp_path / 'run', workers=workers)
    assert manifest['status'] == 'interrupted' and manifest['error'] == 'KeyboardInterrupt'
    lines = (tmp_path / 'run' / 'matches.jsonl').read_text(encoding='utf-8').splitlines()
    rows = [json.loads(l) for l in lines]                           # every written line is complete JSON
    ids = [r['id'] for r in rows]
    assert len(ids) == len(set(ids)) and all(r['root_seed'] != 13 for r in rows)
    order = [j['id'] for j in schedule(c)]
    assert ids == order[:len(ids)]                                    # an exact prefix of the schedule (no gaps)
    assert json.loads((tmp_path / 'run' / 'manifest.json').read_text())['completed_matches'] == len(rows)
    assert (tmp_path / 'run' / 'summary.json').is_file()
    assert not multiprocessing.active_children()


def test_summary_combat_aggregates(tmp_path):
    run_evaluation(_config(max_steps=400), tmp_path / 'run')
    s = summarize(tmp_path / 'run')
    a = s['overall']['a']
    for key in ('damage_dealt_mean', 'damage_taken_mean', 'strikes_landed_mean', 'strikes_attempted_mean',
                'final_stamina_mean', 'final_health_mean'):
        assert a[key] is not None
    assert a['strikes_attempted_mean'] > 0 and 0 <= a['strike_accuracy'] <= 1
    rows, _ = read_rows(tmp_path / 'run')
    assert compute_summary(rows) == s                                # pure function, same numbers


# ------------------------------------------------------------------ model registry

def test_registry_register_list_validate_remove(tmp_path, monkeypatch):
    from ufc_env.registry import ModelRegistry, main as models_main
    reg = ModelRegistry(tmp_path / 'models.json')
    assert {'scripted', 'native-hard', 'native-hard-adaptive'} <= set(reg.entries())
    assert reg.get('native-hard')['information_access'] == 'privileged'
    with pytest.raises(ValueError): reg.register('native-hard', 'ufc_env.agents:ScriptedAgent')
    weights = tmp_path / 'w' / 'model.zip'; weights.parent.mkdir(); weights.write_bytes(b'fake weights')
    entry = reg.register('my-model', 'ufc_env.agents:ScriptedAgent', kwargs={'cadence': 9}, version='1',
                         algorithm='scripted', description='test entry')
    assert entry['information_access'] == 'public_observation' and entry['source'] == 'registry'
    assert reg.spec('my-model') == {'class': 'ufc_env.agents:ScriptedAgent', 'kwargs': {'cadence': 9}}
    with pytest.raises(ValueError): reg.register('my-model', 'ufc_env.agents:ScriptedAgent')
    reg.update('my-model', description='changed', checkpoint=str(weights))
    got = reg.get('my-model')
    assert got['description'] == 'changed' and len(got['checkpoint_sha256']) == 64
    assert reg.validate('my-model')['valid']
    weights.write_bytes(b'tampered')
    assert not reg.validate('my-model')['valid']
    with pytest.raises(TypeError): reg.register('bad', 'ufc_env.rewards:RewardConfig')
    assert models_main(['--registry', str(tmp_path / 'models.json'), 'remove', 'my-model']) == 0
    assert weights.exists()                                           # never deletes model files
    assert 'my-model' not in reg.entries()


def test_registry_models_in_evaluation_config(tmp_path, monkeypatch):
    from ufc_env.registry import ModelRegistry
    monkeypatch.setenv('UFC_MODEL_REGISTRY', str(tmp_path / 'models.json'))
    ModelRegistry().register('fast-jabber', 'ufc_env.agents:ScriptedAgent', kwargs={'cadence': 7}, version='0.1')
    cfg = tmp_path / 'eval.toml'
    cfg.write_text('seeds = [1]\nmax_steps = 20\n[agents.mine]\nmodel = "fast-jabber"\n[agents.ref]\nmodel = "native-easy"\n'
                   '[[matchups]]\nagent_a = "mine"\nagent_b = "ref"\nfighters_a = [0]\nfighters_b = [1]\n', encoding='utf-8')
    config = load_config(cfg)
    assert config['agents']['mine'] == {'class': 'ufc_env.agents:ScriptedAgent', 'kwargs': {'cadence': 7}}
    assert config['model_registry']['agents']['ref']['information_access'] == 'privileged'
    manifest = run_evaluation(config, tmp_path / 'run')
    assert manifest['status'] == 'complete' and manifest['config']['model_registry']['agents']['mine']['version'] == '0.1'


# ------------------------------------------------------------------ dashboard

def test_dashboard_report_is_offline_and_uses_the_summary(tmp_path):
    from ufc_env.dashboard import build_report, find_experiments, main as dash_main
    run_evaluation(_config(record_traces='all', max_steps=200), tmp_path / 'runs' / 'exp1')
    c = _config(); c['agents']['b'] = {'class': 'faulty_agents:InterruptingAgent', 'kwargs': {'target': 12}}
    run_evaluation(c, tmp_path / 'runs' / 'exp2')
    out = tmp_path / 'report.html'
    assert dash_main([str(tmp_path / 'runs'), '--out', str(out)]) == 0
    page = out.read_text(encoding='utf-8')
    assert 'http://' not in page.replace('http://127.0.0.1', '') and 'https://' not in page   # no external assets
    assert '<script' not in page
    assert 'exp1' in page and 'exp2' in page and 'interrupted' in page and 'complete' in page
    exps = {e['name']: e for e in find_experiments([tmp_path / 'runs'])}
    assert exps['exp1']['summary'] == json.loads((tmp_path / 'runs' / 'exp1' / 'summary.json').read_text())
    assert len(exps['exp1']['traces']) == exps['exp1']['completed']
    assert 'prefers-color-scheme: dark' in page


def test_dashboard_server_binds_loopback(tmp_path):
    import threading, urllib.request
    from ufc_env.dashboard import serve
    run_evaluation(_config(), tmp_path / 'runs' / 'exp')
    httpd = serve([tmp_path / 'runs'], port=0)
    assert httpd.server_address[0] == '127.0.0.1'
    t = threading.Thread(target=httpd.serve_forever, daemon=True); t.start()
    try:
        body = urllib.request.urlopen(f'http://127.0.0.1:{httpd.server_address[1]}/', timeout=10).read().decode()
        assert 'Experiments' in body and 'exp' in body
    finally:
        httpd.shutdown(); httpd.server_close()


def test_dashboard_and_registry_never_emit_user_text_as_markup(tmp_path, monkeypatch):
    from ufc_env.dashboard import build_report
    from ufc_env.registry import ModelRegistry, main as models_main
    evil = '<script>alert(1)</script>"\'><img src=x onerror=alert(2)>'
    monkeypatch.setenv('UFC_MODEL_REGISTRY', str(tmp_path / 'models.json'))
    reg = ModelRegistry()
    reg.register(evil, 'ufc_env.agents:ScriptedAgent', version=evil, description=evil, algorithm=evil)
    assert reg.get(evil)['description'] == evil                      # stored as data, unchanged
    q, ref = json.dumps, 'ref<svg onload=alert(3)>'                   # JSON strings are valid TOML basic strings
    cfg = tmp_path / 'eval.toml'
    lines = ['seeds = [1, 2]', 'side_swap = true', 'max_steps = 300', f'[agents.{q(evil)}]', f'model = {q(evil)}',
             f'[agents.{q(ref)}]', 'class = "ufc_env.agents:NoopAgent"', '[[matchups]]', f'agent_a = {q(evil)}',
             f'agent_b = {q(ref)}', 'fighters_a = [0]', 'fighters_b = [1]']
    cfg.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    manifest = run_evaluation(load_config(cfg), tmp_path / 'runs' / 'exp')
    assert manifest['status'] == 'complete'
    page = build_report([tmp_path / 'runs'], tmp_path / 'report.html').read_text(encoding='utf-8')
    for raw in ('<script', '<img', '<svg onload', 'onerror=alert(2)>', '"\'>'):
        assert raw not in page
    assert '&lt;script&gt;alert(1)&lt;/script&gt;' in page and '&lt;img src=x onerror=alert(2)&gt;' in page
    import html.parser
    class Tags(html.parser.HTMLParser):
        found = []
        def handle_starttag(self, tag, attrs): self.found.append((tag, dict(attrs)))
    p = Tags(); p.feed(page)
    assert not [t for t, a in p.found if t in ('script', 'img', 'iframe', 'object', 'embed')]
    assert not [a for _, a in p.found if any(k.startswith('on') for k in a)]       # no event-handler attributes
    assert models_main(['list']) == 0                                    # terminal output only
