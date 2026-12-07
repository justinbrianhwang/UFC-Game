"""Write the machine-readable contracts to docs/spec/ (checked against the code by the test suite).

    python tools/export_specs.py [--check]
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import sys

OUT = Path(__file__).resolve().parents[1] / "docs" / "spec"


def specs() -> dict[str, dict]:
    from ufc_env import _core
    from ufc_env.schema import action_spec, observation_spec
    from ufc_env.rewards import AdvancedRewardConfig, RewardConfig
    return {
        "observation_schema_v1.json": observation_spec(1),
        "observation_schema_v2.json": observation_spec(2),
        "action_schema_v1.json": action_spec(1),
        "action_schema_v2.json": action_spec(2),
        "rewards.json": {"reward_v1": RewardConfig().to_dict(), "reward_v2": AdvancedRewardConfig().to_dict()},
        "rulesets.json": {"legacy": {"observation_schema": 1, "action_schema": 1, "trace_schema": 1, "default": True},
                          "advanced": {"version": f"advanced-{_core.ADVANCED_RULESET_VERSION}", "observation_schema": 2,
                                       "action_schema": 2, "trace_schema": 2, "default": False},
                          "live_protocol": {"min": 1, "max": _core.LIVE_PROTOCOL_VERSION}},
    }


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    bad = []
    for name, data in specs().items():
        text = json.dumps(data, indent=1, sort_keys=False) + "\n"
        path = OUT / name
        if a.check:
            if not path.is_file() or path.read_text(encoding="utf-8") != text: bad.append(name)
        else:
            OUT.mkdir(parents=True, exist_ok=True); path.write_text(text, encoding="utf-8", newline="\n")
    if bad: print("out of date:", ", ".join(bad)); return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
