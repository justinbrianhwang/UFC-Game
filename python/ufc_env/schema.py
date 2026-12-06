"""Versioned, bounded observation and action contracts (no hidden combat state)."""
from __future__ import annotations
from dataclasses import dataclass
from typing import Any
import numpy as np
from gymnasium import spaces
from . import _core

SDK_VERSION = "2.2.2.dev0"
OBSERVATION_SCHEMA_VERSION = 1
ACTION_SCHEMA_VERSION = 1
CONTROL_DT = 1 / 60
ACTION_NVECS = (3, 2, 2, 12, 3)
STATES = ("idle", "walking", "attacking", "guarding", "dodging", "hit_stun", "knockdown", "knockout", "victory")
PHASES = ("none", "startup", "active", "recovery")
ATTACKS = ("none", "jab", "cross", "hook", "uppercut", "body_punch", "low_kick", "middle_kick", "high_kick", "takedown", "clinch", "special")
STYLES = ("pressure_boxer", "counter_striker", "pocket_boxer", "all_rounder", "volume_striker", "power_striker", "grappler", "wrestler")
ROSTER = _core.roster()


def observation_spec() -> dict[str, Any]:
    """Ordered scalar specification; clipping is part of schema 1."""
    fields = []
    for side in ("self", "opponent"):
        def add(name: str, scale: float = 1, signed: bool = False) -> None:
            fields.append({"name": f"{side}.{name}", "dtype": "float32", "range": [-1 if signed else 0, 1],
                           "normalization": f"clip(raw/{scale:g}, {'-1' if signed else '0'}, 1)"})
        add("signed_distance", 1420, True)
        add("wall_behind", 1420); add("wall_ahead", 1420)
        for name in ("health", "stamina", "head_damage", "body_damage", "leg_damage"):
            add(name, 100)
        for name in STATES: add(f"state.{name}")
        for name in PHASES: add(f"phase.{name}")
        for name in ATTACKS: add(f"attack.{name}")
        add("phase_progress"); add("special_cooldown", 30); add("knockdowns", 4)
        add("guarding"); add("dodging")
        for name in ("power", "speed", "stamina", "defense", "grappling"): add(f"stats.{name}", 100)
        for name in STYLES: add(f"style.{name}")
    for name, scale in (("round", 5), ("max_rounds", 5), ("round_time_left", 60)):
        fields.append({"name": name, "dtype": "float32", "range": [0, 1], "normalization": f"clip(raw/{scale}, 0, 1)"})
    for name in ("intro", "fighting", "break", "finished"):
        fields.append({"name": f"round_phase.{name}", "dtype": "float32", "range": [0, 1], "normalization": "one-hot"})
    return {"version": OBSERVATION_SCHEMA_VERSION, "dtype": "float32", "shape": [len(fields)], "fields": fields,
            "coordinates": "All positions projected onto observer's pre-action facing; opponent signed distance is negative."}

_SPEC = observation_spec()
_NAMES = tuple(f["name"] for f in _SPEC["fields"])
_LOW = np.array([f["range"][0] for f in _SPEC["fields"]], dtype=np.float32)

def observation_space() -> spaces.Box:
    return spaces.Box(_LOW.copy(), np.ones(len(_NAMES), dtype=np.float32), dtype=np.float32)

def action_space() -> spaces.MultiDiscrete:
    return spaces.MultiDiscrete(ACTION_NVECS)

@dataclass(frozen=True)
class AgentObservation:
    """Private snapshot per agent. vector and to_dict expose identical normalized fields."""
    vector: np.ndarray
    side: int

    def to_dict(self) -> dict[str, float]:
        return dict(zip(_NAMES, map(float, self.vector)))


def encode_observation(raw: Any, side: int, fighters: tuple[int, int]) -> AgentObservation:
    data = raw.to_dict() if hasattr(raw, "to_dict") else raw
    facing = data["fighters"][side]["facing"]
    values: list[float] = []
    def hot(index: int, size: int) -> list[int]:
        return [int(j == index) for j in range(size)]
    for i in (side, 1-side):
        f = data["fighters"][i]; other = data["fighters"][1-i]
        behind, ahead = f["x"] - 250, 1670 - f["x"]
        if facing < 0: behind, ahead = ahead, behind
        values.extend(((other["x"]-f["x"]) * facing / 1420, behind / 1420, ahead / 1420))
        values.extend(f[k] / 100 for k in ("health", "stamina", "headDamage", "bodyDamage", "legDamage"))
        values.extend(hot(f["state"], 9)); values.extend(hot(f["phase"], 4))
        values.extend(hot(0 if f["phase"] == 0 else f["attack"]+1, 12))
        values.extend((f["phaseProgress"], f["specialCooldown"]/30, f["knockdowns"]/4,
                       int(f["state"] == 3), int(f["state"] == 4)))
        profile = ROSTER[fighters[i]]
        values.extend(profile["stats"][k]/100 for k in ("power", "speed", "stamina", "defense", "grappling"))
        values.extend(hot(profile["style"], 8))
    values.extend((data["round"]/5, data["maxRounds"]/5, data["roundTimeLeft"]/60))
    values.extend(hot(data["roundPhase"], 4))
    vector = np.clip(np.asarray(values, dtype=np.float32), _LOW, 1)
    vector.flags.writeable = False
    return AgentObservation(vector, side)
