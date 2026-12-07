"""Model zoo (Phase 4): baselines and catalogues (no torch) and bounded training checks (marker ``train``)."""
import json
from pathlib import Path

import numpy as np
import pytest

from ufc_env import _core
from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.zoo.baselines import PublicAdaptiveAgent, RandomAgent, RuleBasedAgent
from ufc_env.zoo.catalogue import action_table, catalogue, catalogue_mask, spec
from ufc_env.zoo.wrappers import HistoryBuffer


def test_catalogues_are_valid_and_published():
    for schema in (1, 2):
        table = action_table(schema)
        assert len(table) == len(catalogue(schema)) and table[0].tolist()[:5] == [1, 0, 0, 0, 0]   # index 0 = no-op
        s = spec(schema); json.dumps(s)
        assert s["size"] == len(table) and s["omitted"]
    assert len(catalogue(2)) > len(catalogue(1))
    s = MatchSession(7, 1, ruleset="advanced"); s.reset(1)
    m = catalogue_mask(s.action_mask(0), 2)
    assert m[catalogue(2).index("noop")] and not m[catalogue(2).index("choke")]


@pytest.mark.parametrize("ruleset", ["legacy", "advanced"])
def test_baselines_play_complete_matches(ruleset):
    for a, b in ((RandomAgent(), RuleBasedAgent()), (RandomAgent(use_mask=True), PublicAdaptiveAgent()),
                 (RuleBasedAgent(), NativeAIAgent("Easy"))):
        s = MatchSession(7, 1, agents=(a, b), ruleset=ruleset, max_steps=6000)
        s.reset(11)
        while s.category == "running": s.step()
        assert s.category in ("natural", "truncated")


def test_mask_aware_random_only_picks_available_grapples():
    def unavailable(use_mask):
        agent = RandomAgent(use_mask=use_mask)
        s = MatchSession(7, 1, agents=(agent, NativeAIAgent("Easy")), ruleset="advanced", max_steps=1500)
        s.reset(3); bad = 0
        while s.category == "running":
            obs = s.observations()
            action = agent.act(obs[0])
            bad += not obs[0].action_mask[22 + int(action[5])]      # grapple values start at 3+2+2+12+3 = 22
            s.step((action, s.agents[1].act(obs[1])))
        return bad
    assert unavailable(True) == 0 and unavailable(False) > 0


def test_public_adaptive_agent_resets_its_history():
    a = PublicAdaptiveAgent()
    s = MatchSession(7, 1, agents=(a, NativeAIAgent("Hard")), ruleset="advanced", max_steps=3000)
    s.reset(5)
    while s.category == "running": s.step()
    assert sum(a.seen.values()) > 0
    s.reset(6)
    assert sum(a.seen.values()) == 0 and a.shots == 0


def test_history_buffer_padding_and_reset():
    h = HistoryBuffer(4, 3)
    x = h.reset(np.ones(3))
    assert x.shape == (4, 4) and x[:3, -1].sum() == 0 and x[3, -1] == 1
    for i in range(5): x = h.push(np.full(3, i))
    assert x[:, 0].tolist() == [1, 2, 3, 4] and x[:, -1].tolist() == [1, 1, 1, 1]
    assert h.reset(np.zeros(3))[:3, -1].sum() == 0          # nothing crosses episodes


def test_bc_split_never_shares_trajectories_and_command_encoding():
    from ufc_env.zoo.bc import command_to_vector, split_by_trajectory
    traj = np.repeat(np.arange(8), 50)
    split = split_by_trajectory(traj, 3)
    sets = [set(traj[split[k]]) for k in ("train", "validation", "test")]
    assert not (sets[0] & sets[1]) and not (sets[0] & sets[2]) and not (sets[1] & sets[2])
    c = _core.FighterCommand(); c.moveDir = -1.0; c.feint = True; c.attack = _core.AttackType.Cross; c.grapple = _core.GrappleAction.Control
    assert command_to_vector(c, 2).tolist() == [0, 0, 0, 2, 0, 5, 0, 1]


# ------------------------------------------------------------------ bounded training (needs torch / SB3)

@pytest.mark.train
@pytest.mark.parametrize("family", ["dqn", "ppo_lstm", "ppo_transformer", "vit_ppo", "bc"])
def test_family_trains_saves_reloads_and_plays(tmp_path, family):
    pytest.importorskip("stable_baselines3"); pytest.importorskip("sb3_contrib")
    from ufc_env.zoo.train import TrainSpec, train
    r = train(TrainSpec(family=family, out=str(tmp_path / family), timesteps=512, image_size=48, max_steps=1200,
                        eval_max_steps=600, bc_episodes=3, bc_epochs=2))
    assert r["parameter_change_l2"] > 0 and r["reload_predictions_equal"] and r["optimizer_updates"] > 0
    assert all(e["category"] in ("natural", "truncated") for e in r["evaluation"])
    m = json.loads((tmp_path / family / "model.manifest.json").read_text(encoding="utf-8"))
    ckpt = tmp_path / family / ("model.pt" if family == "bc" else "model.zip")
    import hashlib
    assert m["checkpoint_sha256"] == hashlib.sha256(ckpt.read_bytes()).hexdigest()
    assert m["information_access"] == "public_observation" and m["ruleset"] == "advanced"


@pytest.mark.train
def test_zoo_agent_refuses_incompatible_matches_and_registry_records_content(tmp_path, monkeypatch):
    pytest.importorskip("sb3_contrib")
    from ufc_env.registry import ModelRegistry
    from ufc_env.zoo.policy import ZooPolicyAgent
    from ufc_env.zoo.train import TrainSpec, train
    train(TrainSpec(family="ppo_lstm", out=str(tmp_path / "m"), timesteps=256, max_steps=600, eval_max_steps=300,
                    eval_seeds=(20000,)))
    ckpt = tmp_path / "m" / "model.zip"
    agent = ZooPolicyAgent(str(ckpt))
    legacy = MatchSession(7, 1, agents=(agent, NativeAIAgent("Easy")))
    with pytest.raises(Exception): legacy.reset(1)            # advanced policy, Legacy match: refused before acting
    # recurrent state starts fresh every episode: same seed -> same actions
    a = ZooPolicyAgent(str(ckpt))
    def actions(seed):
        s = MatchSession(7, 1, agents=(a, NativeAIAgent("Easy")), ruleset="advanced", max_steps=200)
        s.reset(seed); out = []
        while s.category == "running":
            out.append(a.act(s.observations()[0]).tolist()); s.step()
        return out
    first = actions(4); actions(9)
    assert actions(4) == first
    reg = ModelRegistry(tmp_path / "models.json")
    e1 = reg.register("lstm-a", "ufc_env.zoo.policy:ZooPolicyAgent", checkpoint=str(ckpt))
    assert e1["family"] == "ppo_lstm" and e1["ruleset"] == "advanced" and e1["observation_schema_version"] == 2
    e2 = reg.register("lstm-b", "ufc_env.zoo.policy:ZooPolicyAgent", checkpoint=str(ckpt))
    assert e2["same_content_as"] == "lstm-a" and e2["content_id"] == e1["content_id"]
    reg.remove("lstm-a"); assert ckpt.is_file()               # removing an entry never deletes weights
    from ufc_env.registry import resolve_models
    with pytest.raises(ValueError): resolve_models({"agents": {"x": {"model": "lstm-b"}}}, reg)   # Legacy config
    ckpt.write_bytes(ckpt.read_bytes() + b"x")
    with pytest.raises(ValueError): reg.register("tampered", "ufc_env.zoo.policy:ZooPolicyAgent", checkpoint=str(ckpt))
