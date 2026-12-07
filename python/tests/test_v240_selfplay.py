"""Self-play population, frozen opponents and the local league (Phase 5)."""
import json
from pathlib import Path

import numpy as np
import pytest

from ufc_env.core import MatchSession
from ufc_env.league import elo, run_league
from ufc_env.selfplay import PolicyPopulation, PoolOpponentAgent


def _pop(tmp_path, sampling, n=3):
    pop = PolicyPopulation(tmp_path / "pop", max_snapshots=n, sampling=sampling, seed=1)
    pop.add_baseline("rule", {"class": "ufc_env.zoo.baselines:RuleBasedAgent"})
    pop.add_baseline("random", {"class": "ufc_env.zoo.baselines:RandomAgent"})
    return pop


def test_population_sampling_rules_and_determinism(tmp_path):
    u = _pop(tmp_path / "u", "uniform"); assert np.allclose(u.weights(), [0.5, 0.5])
    r = _pop(tmp_path / "r", "recent"); assert r.weights()[1] > r.weights()[0]
    p = _pop(tmp_path / "p", "pfsp")
    for _ in range(9): p.record("baseline:rule", True)          # the learner beats `rule` -> sample `random` more
    p.record("baseline:random", False)
    assert p.weights()[1] > p.weights()[0]
    a, b = _pop(tmp_path / "a", "uniform"), _pop(tmp_path / "b", "uniform")
    assert [a.sample()["id"] for _ in range(20)] == [b.sample()["id"] for _ in range(20)]
    with pytest.raises(ValueError): PolicyPopulation(tmp_path / "x", sampling="elo")


def test_snapshot_retention_deletes_only_its_own_copies(tmp_path):
    pop = _pop(tmp_path, "uniform", n=2)
    src = tmp_path / "learner"; src.mkdir()
    for step in range(4):
        ckpt = src / f"m{step}.zip"; ckpt.write_bytes(bytes([step]) * 64)
        ckpt.with_suffix(".manifest.json").write_text("{}")
        pop.add_snapshot(ckpt, step)
    snaps = [m for m in pop.members if m["kind"] == "snapshot"]
    assert [m["step"] for m in snaps] == [2, 3] and len(pop.removed) == 2
    assert all((src / f"m{s}.zip").is_file() for s in range(4))   # researcher files are never deleted
    assert len(list((tmp_path / "pop").iterdir())) == 2


def test_pool_opponent_is_fixed_for_an_episode_and_logged(tmp_path):
    pop = _pop(tmp_path, "uniform")
    log = []
    opp = PoolOpponentAgent(pop, log)
    s = MatchSession(7, 1, agents=(None, opp), ruleset="advanced", max_steps=50)
    for seed in range(6):
        s.reset(seed)
        member = opp.member["id"]
        while s.category == "running": s.step(({}, opp.act(s.observations()[1])))
        assert opp.member["id"] == member
    assert len(log) == 6 and {e["opponent"] for e in log} <= {"baseline:rule", "baseline:random"}


def test_league_round_robin_is_independent_of_workers_and_excludes_failures(tmp_path):
    league = {"participants": {"rule": {"class": "ufc_env.zoo.baselines:RuleBasedAgent"},
                               "easy": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}},
                               "broken": {"class": "faulty_agents:RaisingAgent", "kwargs": {"after": 30}}},
              "ruleset": "advanced", "seeds": [20000, 20001], "max_steps": 6000}
    a = run_league(league, tmp_path / "w1", workers=1)
    b = run_league(league, tmp_path / "w2", workers=2)
    assert a["elo"] == b["elo"] and a["standings"] == b["standings"] and a["ranking"] == b["ranking"]
    t = a["standings"]["broken"]
    assert t["failed"] == 8 and t["natural"] == 0 and t["win_rate"] is None     # failures never become results
    assert a["head_to_head"]["rule"]["easy"]["natural"] == a["standings"]["rule"]["natural"] - a["head_to_head"]["rule"].get("broken", {}).get("natural", 0)
    rows = [json.loads(l) for l in (tmp_path / "w1" / "fixtures" / "matches.jsonl").read_text().splitlines()]
    shuffled = list(reversed(rows))
    assert elo(shuffled, list(league["participants"])) == elo(rows, list(league["participants"]))   # schedule order, not arrival order


def test_knockout_never_manufactures_a_winner(tmp_path):
    league = {"format": "knockout", "participants": {"a": {"class": "ufc_env.agents:NoopAgent"}, "b": {"class": "ufc_env.agents:NoopAgent"}},
              "ruleset": "advanced", "seeds": [20000], "max_steps": 120}
    r = run_league(league, tmp_path / "ko")
    assert r["champion"] is None and not r["complete"] and r["bracket"][0][0]["status"] == "unresolved"
    assert len(r["bracket"][0][0]["extra_seeds"]) == 2                          # two extra seeds were tried first
    with pytest.raises(ValueError): run_league({**league, "participants": {**league["participants"], "c": {"class": "ufc_env.agents:NoopAgent"}}}, tmp_path / "x")


@pytest.mark.train
def test_selfplay_smoke(tmp_path):
    pytest.importorskip("stable_baselines3")
    from ufc_env.selfplay import SelfPlaySpec, train_selfplay
    r = train_selfplay(SelfPlaySpec(out=str(tmp_path / "sp"), timesteps=2048, refresh=512, pool_size=2, sampling="pfsp",
                                    max_steps=300, league_max_steps=3000, eval_seeds=(20000,)))
    snapshots_sampled = [o for o in r["opponents_sampled"] if o.startswith("snapshot:")]
    assert r["opponent_checkpoints_unchanged"] and len(r["snapshots_created"]) >= 3 and len(snapshots_sampled) >= 2
    assert r["parameter_change_l2"] > 0 and r["population"]["removed"]
