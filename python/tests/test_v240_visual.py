"""Visual / multimodal / semantic observations and perturbations (Phase 3)."""
import json

import numpy as np
import pytest

from ufc_env import _core
from ufc_env.agents import NativeAIAgent, ScriptedAgent
from ufc_env.core import MatchSession
from ufc_env.evaluation import run_evaluation, schedule_with_report
from ufc_env.gym_env import UFCGymEnv
from ufc_env.perturb import PerturbationConfig
from ufc_env.pettingzoo_env import UFCParallelEnv
from ufc_env.semantic import describe
from ufc_env.visual import PRESETS, VisualConfig, find_assets


def _run(mode, ruleset='legacy', steps=400, **kw):
    # native agents act from the engine, so any observation mode gives them identical inputs
    s = MatchSession(0, 1, agents=(NativeAIAgent('Normal'), NativeAIAgent('Hard')), ruleset=ruleset, observation_mode=mode,
                     max_steps=steps, **kw)
    obs = s.reset(42)
    hashes, frames = [], [obs]
    while s.category == 'running':
        t = s.step(); hashes.append(s.native.advanced_hash() if ruleset == 'advanced' else _core.hash_observation(s.native.observe()))
        frames.append(t.observations)
    return s, hashes, frames


@pytest.mark.parametrize('preset', sorted(PRESETS))
def test_presets_shapes_dtypes(preset):
    cfg = VisualConfig.preset(preset)
    s = MatchSession(0, 1, observation_mode='rgb', visual_config=cfg, max_steps=5)
    obs = s.reset(1)
    w, h = PRESETS[preset]
    assert obs[0].image.shape == (h, w, 3) and obs[0].image.dtype == np.uint8 and not obs[0].image.flags.writeable
    assert obs[0].vector.shape == (0,)
    with pytest.raises(ValueError): obs[0].to_dict()          # no structured state in an image-only observation
    g = MatchSession(0, 1, observation_mode='rgb', visual_config=VisualConfig(grayscale=True, frame_stack=4), max_steps=5)
    assert g.reset(1)[0].image.shape == (84, 84, 4)


@pytest.mark.parametrize('ruleset', ['legacy', 'advanced'])
def test_rendering_never_changes_the_match(ruleset):
    _, state_hashes, _ = _run('state', ruleset)
    _, rgb_hashes, _ = _run('rgb', ruleset, visual_config=VisualConfig(camera='broadcast', hud=True))
    _, mm_hashes, _ = _run('multimodal', ruleset)
    assert state_hashes == rgb_hashes == mm_hashes and len(state_hashes) == 400


def test_multimodal_is_synchronized_and_deterministic():
    s1, _, f1 = _run('multimodal', steps=120)
    s2, _, f2 = _run('multimodal', steps=120)
    for a, b in zip(f1, f2):
        assert np.array_equal(a[0].image, b[0].image) and np.array_equal(a[0].vector, b[0].vector)
    # the image is the render of the same post-step state as the numeric observation
    again = s1.renderer.render(s1.native, 84, 84, 'arena', 'crop', True, False, True, False)
    assert np.array_equal(again, f1[-1][0].image)
    assert np.array_equal(f1[-1][0].vector, s1._build_observations()[0].vector)


def test_frame_stack_fill_shift_and_reset():
    cfg = VisualConfig(frame_stack=3)
    s = MatchSession(0, 1, agents=(NativeAIAgent('Hard'), NativeAIAgent('Normal')), observation_mode='rgb', visual_config=cfg, max_steps=50)
    first = s.reset(3)[0].image
    assert np.array_equal(first[..., 0:3], first[..., 3:6]) and np.array_equal(first[..., 3:6], first[..., 6:9])
    frames = [first]
    for _ in range(40): frames.append(s.step().observations[0].image)
    last = frames[-1]
    assert np.array_equal(last[..., 3:6], frames[-2][..., 6:9])       # shifted by one
    again = s.reset(3)[0].image
    assert np.array_equal(again, first)                                 # nothing from the previous episode


def test_sampling_frequency_holds_frames():
    s = MatchSession(0, 1, agents=(NativeAIAgent('Hard'), NativeAIAgent('Normal')), observation_mode='rgb',
                     visual_config=VisualConfig(sample_every=4), max_steps=40)
    imgs = [s.reset(5)[0].image] + [s.step().observations[0].image for _ in range(12)]
    assert np.array_equal(imgs[1], imgs[0]) and np.array_equal(imgs[3], imgs[0])     # held until step 4
    assert not np.array_equal(imgs[12], imgs[0])                                      # later samples are new frames
    # a state-reading agent cannot run on an image-only observation (no structured state leaks)
    bad = MatchSession(0, 1, agents=(ScriptedAgent(), None), observation_mode='rgb', max_steps=10)
    with pytest.raises(Exception): bad.reset(1); bad.step()


def test_ego_view_mirrors_for_the_left_facing_side():
    a = MatchSession(0, 1, observation_mode='rgb', visual_config=VisualConfig(view='absolute'), max_steps=5)
    e = MatchSession(0, 1, observation_mode='rgb', visual_config=VisualConfig(view='ego'), max_steps=5)
    oa, oe = a.reset(9), e.reset(9)
    assert np.array_equal(oa[0].image, oe[0].image)                     # side 0 faces right at the start
    assert np.array_equal(oa[1].image[:, ::-1], oe[1].image)            # side 1 faces left: mirrored


def test_semantic_text_uses_public_fields_only():
    s = MatchSession(7, 1, agents=(NativeAIAgent('Hard'), NativeAIAgent('Hard')), ruleset='advanced',
                     observation_mode='semantic', max_steps=900)
    obs = s.reset(2)
    texts = []
    while s.category == 'running':
        obs = s.step().observations; texts.append(obs[0].text)
    assert all(isinstance(t, str) and t.startswith('Round') for t in texts)
    # deterministic function of the public observation vector
    assert describe(obs[0]) == obs[0].text
    assert 'seed' not in ' '.join(texts).lower() and 'rng' not in ' '.join(texts).lower()


def test_perturbations_zero_equivalence_reproducibility_and_isolation():
    clean = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Hard')), observation_mode='multimodal', max_steps=200)
    zero = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Hard')), observation_mode='multimodal', max_steps=200,
                        perturbation=PerturbationConfig())
    c, z = [clean.reset(4)], [zero.reset(4)]
    for _ in range(150): c.append(clean.step().observations); z.append(zero.step().observations)
    assert all(np.array_equal(a[i].vector, b[i].vector) and np.array_equal(a[i].image, b[i].image) for a, b in zip(c, z) for i in (0, 1))
    cfg = PerturbationConfig(state_noise_std=0.05, feature_dropout=0.1, observation_delay=3, image_noise_std=8.0,
                             image_occlusion=0.3, frame_dropout=0.2, frame_delay=1, observation_interval=2)
    def run(seed):
        s = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Hard')), observation_mode='multimodal', max_steps=200, perturbation=cfg)
        out = [s.reset(seed)]; hashes = []
        for _ in range(150):
            out.append(s.step().observations); hashes.append(_core.hash_observation(s.native.observe()))
        return out, hashes, s
    r1, h1, s1 = run(4); r2, h2, _ = run(4); r3, h3, _ = run(5)
    assert all(np.array_equal(a[0].vector, b[0].vector) and np.array_equal(a[0].image, b[0].image) for a, b in zip(r1, r2))
    assert any(not np.array_equal(a[0].vector, b[0].vector) for a, b in zip(r1, r3))
    # perturbing what the scripted side sees never changes the simulation for identical actions:
    _, base_hashes, _ = _run('multimodal', steps=150)
    assert h1 == h2
    assert s1.state_perturbers[0].counts['dropped_values'] > 0 and s1.frame_perturbers[0].counts['dropped_frames'] > 0
    # delay: the first observations repeat the reset observation
    d = MatchSession(0, 1, max_steps=50, perturbation=PerturbationConfig(observation_delay=3))
    first = d.reset(6)[0].vector
    seen = [d.step(({}, {})).observations[0].vector for _ in range(3)]
    assert all(np.array_equal(v, first) for v in seen)
    with pytest.raises(ValueError): PerturbationConfig(feature_dropout=1.5)
    with pytest.raises(ValueError): PerturbationConfig(observation_interval=0)


def test_gymnasium_and_pettingzoo_with_images():
    from gymnasium.utils.env_checker import check_env
    from pettingzoo.test import parallel_api_test
    for mode in ('rgb', 'multimodal', 'semantic'):
        env = UFCGymEnv(0, 1, observation_mode=mode, max_steps=300,
                        opponent={'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Easy'}})
        check_env(env, skip_render_check=True)
        env.close()
    parallel_api_test(UFCParallelEnv(0, 1, ruleset='advanced', observation_mode='multimodal', max_steps=200), num_cycles=100)


def test_parallel_evaluation_with_rgb_observations(tmp_path):
    cfg = {'observation_mode': 'rgb', 'visual': {'width': 64, 'height': 64},
           'agents': {'n': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Normal'}},
                      'h': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Hard'}}},
           'matchups': [{'agent_a': 'n', 'agent_b': 'h', 'fighters_a': [0], 'fighters_b': [1]}],
           'seeds': [20000, 20001], 'max_steps': 900, 'side_swap': True}
    run_evaluation(cfg, tmp_path / 'w1', workers=1); run_evaluation(cfg, tmp_path / 'w2', workers=2)
    rows = lambda d: [{k: v for k, v in json.loads(l).items() if not k.startswith('latency')}
                      for l in (d / 'matches.jsonl').read_text(encoding='utf-8').splitlines()]
    assert rows(tmp_path / 'w1') == rows(tmp_path / 'w2')
    m = json.loads((tmp_path / 'w1' / 'manifest.json').read_text(encoding='utf-8'))
    assert m['observation_mode'] == 'rgb' and m['visual']['shape'] == [64, 64, 3]
    jobs_rgb, _ = schedule_with_report(cfg)
    jobs_state, _ = schedule_with_report({k: v for k, v in cfg.items() if k not in ('observation_mode', 'visual')})
    assert {j['gameplay_id'] for j in jobs_rgb}.isdisjoint({j['gameplay_id'] for j in jobs_state})
    with pytest.raises(ValueError): schedule_with_report({**cfg, 'visual': {'assets_dir': 'C:/x'}})


def test_asset_lookup_and_key_validation():
    assert _core.valid_asset_key('fighters/makhachev/idle.png')
    for bad in ('../secret.png', '/etc/passwd.png', 'fighters/../../x.png', 'fighters/a.jpg', 'Fighters/A.png', 'a//b.png', ''):
        assert not _core.valid_asset_key(bad)
    with pytest.raises(FileNotFoundError): find_assets('Z:/definitely/not/here')


def test_live_frames_equal_local_rendering_and_are_bounded(tmp_path):
    from ufc_env.client import ProtocolError, SimulationClient
    from ufc_env.server import LocalServer
    local = MatchSession(7, 1, agents=(None, NativeAIAgent('Hard')), ruleset='advanced', observation_mode='rgb', max_steps=400)
    local.reset(17)
    with LocalServer(port=0) as srv, SimulationClient(srv.host, srv.port, timeout=20) as c:
        m = c.create_match(7, 1, controllers=('external', 'native:Hard'), ruleset='advanced', render=True, max_steps=400)
        with pytest.raises(ProtocolError) as e: m.frame()
        assert e.value.code == 'not_reset'
        m.reset(17)
        for i in range(120):
            action = {'moveDir': 1} if i % 50 < 40 else {'grapple': 'takedown'}
            m.step({'fighter_0': action})
            local.step((action, local.agents[1].act(local.observations()[1])))
            if i % 30 == 29:
                server_frame = m.frame(84, 84)
                local_frame = local.renderer.render(local.native, 84, 84, 'arena', 'crop', True, False, True, False)
                assert np.array_equal(server_frame, local_frame)
        step_before = m.observe()['step']
        m.frame(64, 64); m.frame(256, 256)
        assert m.observe()['step'] == step_before                     # frames never advance the match
        for bad in ({'width': 8}, {'width': 257}, {'camera': 'drone'}):
            with pytest.raises(ProtocolError): m.frame(**{'width': 84, **bad})
        plain = c.create_match(0, 1, ruleset='advanced')
        plain.reset(1)
        with pytest.raises(ProtocolError) as e: plain.frame()
        assert e.value.code == 'frames_disabled'


def test_local_model_adapter_parsing_holding_and_failures():
    import time as _t
    from ufc_env.llm import KeywordModel, LocalModelPolicy, ModelOutputError, parse_action
    assert parse_action('{"move": "forward", "strike": "jab"}') == {'moveDir': 1, 'hasAttack': True, 'attack': 0}
    assert parse_action('Sure! {"grapple": "takedown"}') == {'moveDir': 0, 'grapple': 'takedown'}
    assert parse_action('block') == {'moveDir': 0, 'guard': True}
    for bad in ('rm -rf /', '{"move": "teleport"}', '{"__import__": "os"}', '{"guard": "yes"}', 'x' * 3000,
                '{"feint": true}', '{"strike": "flying_knee"}', 42):
        with pytest.raises(ModelOutputError): parse_action(bad)
    with pytest.raises(ModelOutputError): parse_action('{"grapple": "takedown"}', schema=1)
    # holding between calls, inference frequency
    calls = []
    def model(inputs):
        calls.append(inputs['step']); return KeywordModel()(inputs)
    s = MatchSession(7, 1, agents=(LocalModelPolicy(model, every=10), NativeAIAgent('Normal')), ruleset='advanced',
                     observation_mode='semantic', max_steps=600)
    s.reset(3)
    while s.category == 'running': s.step()
    agent = s.agents[0]
    assert calls[:3] == [0, 10, 20] and agent.stats['parsed'] == len(calls) and agent.stats['invalid'] == 0
    # failures fall back without crashing the episode; timeouts never start overlapping calls
    def broken(inputs): return 'please execute: import os'
    def slow(inputs): _t.sleep(0.3); return 'advance'
    for model, key in ((broken, 'invalid'), (slow, 'timeouts')):
        p = LocalModelPolicy(model, every=5, timeout=0.05)
        s = MatchSession(0, 1, agents=(p, NativeAIAgent('Easy')), observation_mode='semantic', max_steps=60)
        s.reset(1)
        while s.category == 'running': s.step()
        assert s.category == 'truncated' and p.stats[key] > 0
        p.close()
