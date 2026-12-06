"""Regression tests for the v2.2.1 fixes: duplicate gameplay in schedules, the corrected-dataset
tool, and seeded automatic resets of the Gymnasium adapter."""
import json
from collections import Counter, defaultdict
from pathlib import Path

import pytest

from ufc_env.evaluation import (deduplicate_results, gameplay_identity, run_evaluation, schedule,
                                schedule_with_report, summarize)
from ufc_env.gym_env import UFCGymEnv


def _config(fighters_a, fighters_b, *, fighter_swap, side_swap=True, seeds=(0,), agents=None, matchups=None):
    agents = agents or {'a': {'class': 'ufc_env.agents:NoopAgent'}, 'b': {'class': 'ufc_env.agents:ScriptedAgent'}}
    matchups = matchups or [{'agent_a': 'a', 'agent_b': 'b', 'fighters_a': fighters_a, 'fighters_b': fighters_b}]
    return {'agents': agents, 'matchups': matchups, 'seeds': list(seeds), 'side_swap': side_swap,
            'fighter_swap': fighter_swap, 'max_steps': 3}


def _identities(config, jobs):
    return [gameplay_identity(config, j) for j in jobs]


# ----------------------------------------------------------------------------------- scheduler

def test_overlapping_lists_with_fighter_swap_drop_duplicates():
    c = _config([0, 3], [0, 3], fighter_swap=True)
    jobs, duplicates = schedule_with_report(c)
    # 2x2 assignments x 2 sides = 8 unique; fighter_swap re-generates (0,3)<->(3,0): 4 repeated jobs
    assert len(jobs) == 8 and len(duplicates) == 4
    assert len(set(_identities(c, jobs))) == len(jobs)
    assert Counter((j['fighter_a'], j['fighter_b']) for j in jobs) == {(0, 0): 2, (0, 3): 2, (3, 0): 2, (3, 3): 2}
    assert all(d['duplicate_of'] in {j['id'] for j in jobs} for d in duplicates)
    # identical result with fighter_swap disabled
    assert _identities(c, jobs) == _identities(_config([0, 3], [0, 3], fighter_swap=False), schedule(_config([0, 3], [0, 3], fighter_swap=False)))


def test_identical_fighter_matchup_keeps_both_sides():
    c = _config([2], [2], fighter_swap=True)
    jobs, duplicates = schedule_with_report(c)
    assert duplicates == [] and len(jobs) == 2
    assert {j['a_side'] for j in jobs} == {0, 1}
    assert len(set(_identities(c, jobs))) == 2           # agent A on side 0 vs on side 1 is different gameplay


def test_non_overlapping_lists_fighter_swap_adds_new_assignments():
    c = _config([0], [1, 2], fighter_swap=True)
    jobs, duplicates = schedule_with_report(c)
    assert duplicates == []
    assert Counter((j['fighter_a'], j['fighter_b']) for j in jobs) == {(0, 1): 2, (1, 0): 2, (0, 2): 2, (2, 0): 2}
    assert len(jobs) == 8 and len(schedule(_config([0], [1, 2], fighter_swap=False))) == 4


def test_policy_seed_identity_follows_agent_across_sides():
    c = _config([0], [1], fighter_swap=False, seeds=[5])
    jobs = schedule(c)
    assert [j['a_side'] for j in jobs] == [0, 1]
    assert jobs[0]['policy_seed_a'] == jobs[1]['policy_seed_a'] != jobs[0]['policy_seed_b']
    assert jobs[0]['pair_id'] == jobs[1]['pair_id']
    assert gameplay_identity(c, jobs[0]) != gameplay_identity(c, jobs[1])


def test_pairs_after_duplicate_removal_are_complete_and_deterministic():
    c = _config([0, 3, 5], [0, 3, 5], fighter_swap=True, seeds=[1, 2])
    jobs = schedule(c)
    groups = defaultdict(list)
    for j in jobs: groups[j['pair_id']].append(j)
    assert all(len(g) == 2 and {x['a_side'] for x in g} == {0, 1} for g in groups.values())
    assert all(len({(x['fighter_a'], x['fighter_b'], x['root_seed']) for x in g}) == 1 for g in groups.values())
    assert [j['id'] for j in jobs] == [f'm{i:06d}' for i in range(len(jobs))]
    assert jobs == schedule(c)                            # deterministic


def test_different_opponents_are_not_merged():
    agents = {'a': {'class': 'ufc_env.agents:NoopAgent'},
              'easy': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Easy'}},
              'hard': {'class': 'ufc_env.agents:NativeAIAgent', 'kwargs': {'difficulty': 'Hard'}}}
    matchups = [{'agent_a': 'a', 'agent_b': 'easy', 'fighters_a': [0], 'fighters_b': [1]},
                {'agent_a': 'a', 'agent_b': 'hard', 'fighters_a': [0], 'fighters_b': [1]}]
    c = _config(None, None, fighter_swap=False, agents=agents, matchups=matchups)
    jobs, duplicates = schedule_with_report(c)
    assert len(jobs) == 4 and duplicates == []


def test_duplicate_policy_error_and_keep_for_timing(tmp_path):
    c = _config([0, 3], [0, 3], fighter_swap=True)
    c['duplicates'] = 'error'
    with pytest.raises(ValueError, match='repeats the gameplay'):
        schedule(c)
    c['duplicates'] = 'keep_for_timing'
    c['agents']['b'] = {'class': 'ufc_env.agents:NoopAgent'}
    jobs = schedule(c)
    assert len(jobs) == 12 and sum(bool(j.get('duplicate_of')) for j in jobs) == 4
    manifest = run_evaluation(c, tmp_path)
    assert manifest['duplicate_gameplay']['count'] == 4
    summary = summarize(tmp_path)
    assert summary['matches'] == 8 and summary['timing_repeats_excluded'] == 4
    c['duplicates'] = 'sometimes'
    with pytest.raises(ValueError):
        schedule(c)


def test_reference_benchmark_schedule_has_384_unique_matches():
    from ufc_env.evaluation import load_config
    path = Path(__file__).resolve().parents[2] / 'examples' / 'benchmark_reference.toml'
    if not path.is_file():
        pytest.skip('examples/benchmark_reference.toml is only available in a repository checkout')
    c = load_config(path)
    jobs, duplicates = schedule_with_report(c)
    assert len(jobs) == 384 and duplicates == []
    assert len(set(_identities(c, jobs))) == 384
    assert Counter(j['agent_b'] for j in jobs) == {'easy': 96, 'normal': 96, 'hard': 96, 'hard_adaptive': 96}
    # the v2.2.0 setting (fighter_swap = true) describes the same 384 configurations 672 times
    c['fighter_swap'] = True; c['duplicates'] = 'keep_for_timing'
    legacy = schedule(c)
    assert len(legacy) == 672 and sum(bool(j.get('duplicate_of')) for j in legacy) == 288


def test_deduplicate_results_on_a_run_with_repeats(tmp_path):
    c = _config([0, 3], [0, 3], fighter_swap=True)
    c['duplicates'] = 'keep_for_timing'
    c['agents']['b'] = {'class': 'ufc_env.agents:NoopAgent'}
    run_dir = tmp_path / 'run'; run_evaluation(c, run_dir)
    rows = [json.loads(l) for l in (run_dir / 'matches.jsonl').read_text(encoding='utf-8').splitlines()]
    for r in rows: r.pop('duplicate_of', None)            # emulate a v2.2.0 run that did not mark repeats
    (run_dir / 'matches.jsonl').write_text(''.join(json.dumps(r) + '\n' for r in rows), encoding='utf-8')
    result = deduplicate_results(run_dir, tmp_path / 'corrected', source_label='test', source_sha256='0' * 64)
    assert (result['original_rows'], result['unique_configurations'], result['excluded_duplicates']) == (12, 8, 4)
    assert result['excluded_with_differing_gameplay'] == 0
    corrected = tmp_path / 'corrected'
    assert json.loads((corrected / 'summary.json').read_text())['matches'] == 8
    assert (corrected / 'source_manifest.json').is_file() and (corrected / 'excluded_duplicates.jsonl').is_file()
    assert len(rows) == 12                                 # source left untouched
    with pytest.raises(FileExistsError):
        deduplicate_results(run_dir, corrected)


# ------------------------------------------------------------------- Gymnasium automatic reset

def _episode_seeds(env, first_seed, episodes=3, reseed_at=None):
    seeds = []
    for e in range(episodes):
        if e == 0:
            _, info = env.reset(seed=first_seed)
        elif reseed_at is not None and e == reseed_at:
            _, info = env.reset(seed=first_seed)
        else:
            _, info = env.reset()
        seeds.append((info['seeds']['root'], tuple(info['seeds']['policies'])))
        done = False
        while not done:                                    # max_steps=4: episodes end by truncation
            _, _, terminated, truncated, _ = env.step(env.action_space.sample())
            done = terminated or truncated
    return seeds


def _env():
    return UFCGymEnv(0, 1, opponent={'class': 'ufc_env.agents:NoopAgent'}, max_steps=4)


def test_equal_initial_seeds_give_equal_episode_sequences():
    a, b = _env(), _env()
    sa, sb = _episode_seeds(a, 123, 4), _episode_seeds(b, 123, 4)
    assert sa == sb
    assert len({s[0] for s in sa}) == 4                    # automatic resets advance the sequence
    assert sa[0][0] == 123                                 # the explicit seed is still played as given


def test_different_initial_seeds_give_different_sequences():
    assert _episode_seeds(_env(), 123, 3)[1:] != _episode_seeds(_env(), 124, 3)[1:]


def test_explicit_reseed_reproduces_the_sequence():
    env = _env()
    first = _episode_seeds(env, 77, 3)
    again = _episode_seeds(env, 77, 3)
    assert first == again
    restarted = _episode_seeds(env, 77, 4, reseed_at=2)    # seed 77, auto, reseed 77, auto
    assert restarted[2] == restarted[0] and restarted[3] == restarted[1]


def test_seed_zero_is_deterministic_and_advances():
    sa, sb = _episode_seeds(_env(), 0, 3), _episode_seeds(_env(), 0, 3)
    assert sa == sb and sa[0][0] == 0 and len({s[0] for s in sa}) == 3


def test_explicit_seeds_unchanged_and_sources_reported():
    env = _env()
    _, info = env.reset(seed=4242)
    assert info['seeds']['root'] == 4242 and info['seeds']['episode_seed_source'] == 'explicit'
    from ufc_env.core import MatchSession
    from ufc_env.agents import NoopAgent
    reference = MatchSession(0, 1, agents=(None, NoopAgent()))
    reference.reset(4242)
    assert reference.seeds['native'] == info['seeds']['native']
    assert reference.seeds['policies'] == info['seeds']['policies']
    _, info = env.reset()
    assert info['seeds']['episode_seed_source'] == 'wrapper_rng'


def test_unseeded_environment_initialises_from_entropy():
    a, b = _env(), _env()
    _, ia = a.reset(); _, ib = b.reset()
    assert ia['seeds']['episode_seed_source'] == 'wrapper_rng'
    assert ia['seeds']['root'] != ib['seeds']['root']      # 2**-64 chance of a false failure
