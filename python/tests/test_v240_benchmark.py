"""Benchmark suite, shared metrics, statistics and dashboard (Phase 6)."""
import json

import numpy as np
import pytest

from ufc_env.benchmark import conditions, plan, run
from ufc_env.dashboard import benchmark_section, build_report, grappling_table, league_section
from ufc_env.metrics import bootstrap_ci, grappling_metrics, paired_difference, rate


def _g(**kw):
    base = {k: 0 for k in ("clinch_attempts", "clinch_entries", "clinch_breaks", "clinch_control_seconds", "takedown_attempts",
                           "takedowns_landed", "takedown_defense_attempts", "takedowns_defended", "ground_top_seconds",
                           "ground_bottom_seconds", "advances", "advance_attempts", "sweeps", "sweep_attempts", "reversals", "escapes",
                           "escape_attempts", "stand_ups", "stand_up_attempts", "ground_strikes_attempted", "ground_strikes_landed",
                           "ground_strike_damage", "submission_attempts", "submission_finishes", "submission_escapes",
                           "max_submission_progress", "feints", "stance_switches", "cage_pinned_seconds", "rejected_actions")}
    base.update(top_seconds={}, bottom_seconds={}); base.update(kw)
    return base


def test_metrics_match_hand_computed_fixture_and_zero_denominators():
    rows = [{"grappling_a": _g(takedown_attempts=4, takedowns_landed=1, submission_attempts=2, top_seconds={"mount": 3.0}),
             "grappling_b": _g(takedown_attempts=2, takedowns_defended=0, submission_escapes=1), "simulated_seconds": 60},
            {"grappling_a": _g(takedown_attempts=1, takedowns_landed=1, takedowns_defended=1),
             "grappling_b": _g(takedown_attempts=3, submission_attempts=1), "simulated_seconds": 30}]
    m = grappling_metrics([(r, "a") for r in rows])
    assert m["matches"] == 2 and m["takedowns"]["success_rate"] == 2 / 5
    assert m["takedowns"]["defense_rate"] == 1 / 5 and m["takedowns"]["opponent_attempts"] == 5
    assert m["submissions"]["finish_rate"] == 0.0 and m["submissions"]["escape_rate"] == 0.0
    assert m["ground"]["sweep_rate"] is None and m["ground"]["top_seconds_by_position"]["mount"] == 3.0
    assert rate(1, 0) is None
    assert grappling_metrics([({"grappling_a": None}, "a")]) is None          # Legacy rows: no grappling block


def test_bootstrap_and_paired_difference():
    v = np.array([1.0, 0.0, 1.0, 1.0, 0.0, 1.0])
    ci = bootstrap_ci(v, clusters=np.array([0, 0, 1, 1, 2, 2]), seed=1)
    assert ci[0] <= v.mean() <= ci[1]
    assert bootstrap_ci(np.array([1.0]), clusters=np.array([0])) is None        # one cluster: no interval
    p = paired_difference({1: 1.0, 2: 0.0, 3: 1.0}, {1: 0.0, 2: 0.0, 4: 1.0})
    assert p["units"] == 2 and p["missing"] == 2 and p["mean_difference"] == -0.5


def _bench():
    return {"protocol": {"name": "t", "version": 1, "focus": "rule"},
            "base": {"ruleset": "advanced", "seeds": [20000], "max_steps": 2400, "side_swap": True,
                     "agents": {"rule": {"class": "ufc_env.zoo.baselines:RuleBasedAgent"},
                                "easy": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}},
                                "sw": {"class": "ufc_env.zoo.baselines:SwitchingAgent",
                                       "kwargs": {"first": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}},
                                                  "second": {"class": "ufc_env.agents:NoopAgent"}, "switch_step": 300}}},
                     "matchups": [{"agent_a": "rule", "agent_b": "easy", "fighters_a": [7], "fighters_b": [1]}]},
            "conditions": [{"name": "clean", "kind": "clean"},
                           {"name": "zero", "kind": "robustness", "baseline": "clean", "overrides": {"perturbation": {}}},
                           {"name": "noise", "kind": "robustness", "baseline": "clean", "overrides": {"perturbation": {"state_noise_std": 0.2}}},
                           {"name": "ctrl", "kind": "clean"},
                           {"name": "switch", "kind": "adaptation", "switch_step": 300, "control": "ctrl",
                            "overrides": {"matchups": [{"agent_a": "rule", "agent_b": "sw", "fighters_a": [7], "fighters_b": [1]}]}}]}


def test_benchmark_runs_conditions_and_comparisons(tmp_path):
    b = _bench()
    assert plan(b)["clean"]["jobs"] == 2 and plan(b)["switch"]["extra_pre_switch_run"]
    rep = run(b, tmp_path / "bench", workers=1)
    assert set(rep["conditions"]) == {"clean", "zero", "noise", "ctrl", "switch"}
    z = rep["comparisons"]["zero"]
    assert z["absolute_change"] == 0.0 and z["paired"]["units"] >= 1          # zero perturbation = clean
    sw = rep["comparisons"]["switch"]["switching"]
    assert sw["used"] + sw["ended_before_switch"] == 2
    assert rep["conditions"]["clean"]["grappling"]["rule"]["matches"] == 2
    with pytest.raises(FileExistsError): run(b, tmp_path / "bench")
    with pytest.raises(ValueError): conditions({**b, "conditions": [{"name": "x", "kind": "robustness", "baseline": "nope"}]})


def test_dashboard_escapes_untrusted_names_and_handles_missing_fields(tmp_path):
    evil = "<script>alert(1)</script>"
    league = {"format": "round_robin", "participants": [evil, "b"], "ruleset": "advanced", "seeds": [1], "natural_bouts": 0,
              "ranking": None, "standings": {evil: {"W": 0, "D": 0, "L": 0, "truncated": 2, "failed": 0, "points": 0},
                                             "b": {"W": 0, "D": 0, "L": 0, "truncated": 2, "failed": 0, "points": 0}},
              "elo": {"ratings": {evil: 1000, "b": 1000}}, "head_to_head": {}, "cycles": []}
    html = league_section(tmp_path / "league.json", league)
    assert evil not in html and "&lt;script&gt;" in html
    bench = {"protocol": {"name": evil}, "label": evil, "metrics_version": "metrics_v2",
             "conditions": {evil: {"kind": "clean", "partition": evil, "categories": {}, "overall": {}, "efficiency": {"matches_per_second": None}}},
             "comparisons": {}}
    assert evil not in benchmark_section(tmp_path / "benchmark.json", bench)
    g = {evil: {"matches": 1, "takedowns": {"landed": 0, "attempts": 0, "success_rate": None, "defense_rate": None},
                "clinch": {"entries": 0, "attempts": 0}, "ground": {"top_seconds": 0, "bottom_seconds": 0, "advances": 0, "sweeps": 0,
                                                                     "escapes": 0, "top_seconds_by_position": {"mount": 0.0}},
                "ground_strikes": {"landed": 0, "attempted": 0}, "submissions": {"finishes": 0, "attempts": 0,
                                                                                "escaped_opponent_attempts": 0, "opponent_attempts": 0}}}
    out = grappling_table(g)
    assert evil not in out and "n/a" in out                                    # zero denominators shown as n/a
    (tmp_path / "r").mkdir(); (tmp_path / "r" / "league.json").write_text(json.dumps(league))
    page = build_report([tmp_path / "r"], tmp_path / "d.html").read_text(encoding="utf-8")
    assert evil not in page and "http://" not in page and "https://" not in page
