"""Custom fictional fighters (Phase 7.3)."""
import copy
import json
from pathlib import Path
import subprocess
import sys

import pytest

from ufc_env import _core
from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.evaluation import run_evaluation, schedule_with_report
from ufc_env.fighters import describe, index_of, register_fighter

EXAMPLES = Path(__file__).resolve().parents[2] / "examples" / "fighters"
BASE = {"format": "ufc-fighter-1", "id": "test_fighter_x", "name": "Test Fighter", "archetype": "all_rounder",
        "stats": {"power": 80, "speed": 80, "stamina": 80, "defense": 80, "grappling": 80},
        "special": {"name": "Test Combo", "kind": "strikes", "sequence": ["jab", "cross"], "cooldown": 8}}


def _bad(**changes):
    d = copy.deepcopy(BASE); d.update(changes); return d


@pytest.mark.parametrize("definition", [
    _bad(id="../../etc"), _bad(id="Upper"), _bad(id="ab"), _bad(id="topuria"), _bad(format="ufc-fighter-2"),
    _bad(archetype="ninja"), _bad(stance="switch"), _bad(script="import os"), _bad(name="x" * 41),
    _bad(stats={"power": 101, "speed": 80, "stamina": 80, "defense": 80, "grappling": 80}),
    _bad(stats={"power": 80, "speed": 80, "stamina": 80, "defense": 80}),
    _bad(special={"name": "x", "kind": "strikes", "sequence": ["jab"], "cooldown": 8}),
    _bad(special={"name": "x", "kind": "strikes", "sequence": ["jab", "flying_knee"], "cooldown": 8}),
    _bad(special={"name": "x", "kind": "laser", "cooldown": 8}),
    _bad(look={"skin": "red"}), _bad(look={"bulk": 3}), _bad(description="a\nb")])
def test_invalid_definitions_are_refused(definition):
    with pytest.raises(Exception): register_fighter(definition)


def test_registration_identity_and_conflicts():
    a = register_fighter(EXAMPLES / "kai_storm.json")
    assert a >= 8 and register_fighter(EXAMPLES / "kai_storm.json") == a
    d = describe(a)
    assert d["definition"]["id"] == "kai_storm" and len(d["sha256"]) == 64 and d["preset_class"] == "standard"
    other = json.loads((EXAMPLES / "kai_storm.json").read_text(encoding="utf-8")); other["stats"]["power"] = 60
    with pytest.raises(Exception): register_fighter(other)          # same id, different content
    assert index_of("kai_storm") == a and index_of(3) == 3
    with pytest.raises(ValueError): register_fighter(Path(__file__))   # not a .json file
    exp = copy.deepcopy(BASE); exp["id"] = "test_experimental"; exp["stats"]["power"] = 100
    assert describe(register_fighter(exp))["preset_class"] == "experimental"


def test_custom_bout_trace_replays_in_a_fresh_process(tmp_path):
    a, b = register_fighter(EXAMPLES / "kai_storm.json"), register_fighter(EXAMPLES / "rhea_vance.json")
    s = MatchSession(a, b, agents=(NativeAIAgent("Hard"), NativeAIAgent("Hard")), ruleset="advanced", max_steps=3000)
    s.reset(5)
    s.native.start_recording("custom", "{}")
    while s.category == "running": s.step()
    path = tmp_path / "custom.ufctrace"; s.native.save_trace(str(path))
    assert "fighter_defs=" in path.read_text(encoding="utf-8")
    code = "import sys, json; from ufc_env import _core; print(json.dumps(_core.replay_and_verify(sys.argv[1])))"
    out = subprocess.run([sys.executable, "-c", code, str(path)], capture_output=True, text=True, timeout=300, check=True)
    assert json.loads(out.stdout)["verified"]


def test_evaluation_with_custom_fighters_by_id_across_workers(tmp_path):
    cfg = {"ruleset": "advanced", "custom_fighters": [str(EXAMPLES / "kai_storm.json"), str(EXAMPLES / "rhea_vance.json")],
           "agents": {"h": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Hard"}},
                      "n": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Normal"}}},
           "matchups": [{"agent_a": "h", "agent_b": "n", "fighters_a": ["kai_storm"], "fighters_b": ["rhea_vance", 1]}],
           "seeds": [20000], "max_steps": 2400, "side_swap": True}
    jobs, _ = schedule_with_report(cfg)
    assert {j["fighter_a"] for j in jobs} == {"kai_storm"}           # ids, not process-local indices
    run_evaluation(cfg, tmp_path / "w1", workers=1); run_evaluation(cfg, tmp_path / "w2", workers=2)
    rows = lambda d: [{k: v for k, v in json.loads(l).items() if not k.startswith("latency")}
                      for l in (d / "matches.jsonl").read_text(encoding="utf-8").splitlines()]
    assert rows(tmp_path / "w1") == rows(tmp_path / "w2") and len(rows(tmp_path / "w1")) == 4
    changed = copy.deepcopy(cfg); changed["custom_fighters"] = [str(EXAMPLES / "kai_storm.json")]
    changed["matchups"] = [{"agent_a": "h", "agent_b": "n", "fighters_a": ["kai_storm"], "fighters_b": [1]}]
    ids_a = {j["gameplay_id"] for j in jobs if j["fighter_b"] == 1}
    ids_b = {j["gameplay_id"] for j in schedule_with_report(changed)[0]}
    assert ids_a.isdisjoint(ids_b)        # the identity covers the definitions in use (by content)
