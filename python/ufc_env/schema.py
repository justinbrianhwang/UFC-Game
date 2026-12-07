"""Versioned, bounded observation and action contracts (no hidden combat state)."""
from __future__ import annotations
from dataclasses import dataclass
from typing import Any
import numpy as np
from gymnasium import spaces
from . import _core

SDK_VERSION = "2.4.0"
OBSERVATION_SCHEMA_VERSION = 1          # Legacy ruleset (unchanged since 2.2.0)
ACTION_SCHEMA_VERSION = 1
ADVANCED_OBSERVATION_SCHEMA_VERSION = 2  # Advanced ruleset: schema 1 fields, then the advanced block
ADVANCED_ACTION_SCHEMA_VERSION = 2
CONTROL_DT = 1 / 60
ACTION_NVECS = (3, 2, 2, 12, 3)
# schema 2: move, guard, dash, strike, dodge, grapple (GrappleAction 0..12), stance switch, feint
ACTION_NVECS_V2 = (3, 2, 2, 12, 3, 13, 2, 2)
RULESETS = ("legacy", "advanced")
GRAPPLE_ACTIONS = ("none", "clinch_enter", "disengage", "takedown", "defend_takedown", "control", "sweep", "escape",
                   "stand_up", "ground_strike", "choke", "armbar", "defend_submission")
POSITIONS = ("standing", "clinch", "ground")
GROUND_POSITIONS = ("full_guard", "half_guard", "side_control", "mount", "back_control")
SUBMISSIONS = ("none", "choke", "armbar")
VISIBLE_ATTEMPTS = ("none", "clinch_enter", "takedown", "sweep", "ground_strike")
HELD_PROGRESS = ("none", "disengage", "control", "escape", "stand_up")
STATES = ("idle", "walking", "attacking", "guarding", "dodging", "hit_stun", "knockdown", "knockout", "victory")
PHASES = ("none", "startup", "active", "recovery")
ATTACKS = ("none", "jab", "cross", "hook", "uppercut", "body_punch", "low_kick", "middle_kick", "high_kick", "takedown", "clinch", "special")
STYLES = ("pressure_boxer", "counter_striker", "pocket_boxer", "all_rounder", "volume_striker", "power_striker", "grappler", "wrestler")
ROSTER = _core.roster()          # the 8 built-in fighters (custom fighters: roster_entry)


def roster_entry(index: int) -> dict:
    """Roster profile for a built-in or registered custom fighter index."""
    if 0 <= index < len(ROSTER): return ROSTER[index]
    return _core.roster()[index]


def observation_spec(version: int = OBSERVATION_SCHEMA_VERSION) -> dict[str, Any]:
    """Ordered scalar specification; clipping is part of the schema. Version 1 (Legacy ruleset) is
    unchanged; version 2 (Advanced ruleset) is version 1 followed by the advanced block."""
    if version not in (1, 2): raise ValueError("observation schema must be 1 or 2")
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
    spec = {"version": version, "dtype": "float32", "shape": [len(fields)], "fields": fields,
            "coordinates": "All positions projected onto observer's pre-action facing; opponent signed distance is negative."}
    if version == 1: return spec
    def put(name: str, normalization: str, signed: bool = False) -> None:
        fields.append({"name": name, "dtype": "float32", "range": [-1 if signed else 0, 1], "normalization": normalization})
    for side in ("self", "opponent"):
        for name in ("orthodox", "southpaw"): put(f"{side}.stance.{name}", "one-hot")
        put(f"{side}.stance_switch_progress", "0..1 (0 when not switching)")
        put(f"{side}.cage_distance", "clip(px from the nearest fence / 710, 0, 1)")
        put(f"{side}.back_to_cage", "0/1")
        for name in VISIBLE_ATTEMPTS: put(f"{side}.attempt.{name}", "one-hot: visible timed attempt")
        put(f"{side}.attempt_progress", "0..1")
        for name in HELD_PROGRESS: put(f"{side}.held.{name}", "one-hot: held transition being worked")
        put(f"{side}.held_progress", "0..1")
        put(f"{side}.recovery", "clip(seconds of lockout after a failed attempt / 1, 0, 1)")
        for name in ("top", "bottom"): put(f"{side}.ground_role.{name}", "0/1")
    for name in POSITIONS: put(f"position.{name}", "one-hot")
    put("clinch_control", "self's clinch control -1..1 (0 when not in the clinch)", signed=True)
    for name in GROUND_POSITIONS: put(f"ground.{name}", "one-hot (all 0 when not on the ground)")
    for name in SUBMISSIONS: put(f"submission.{name}", "one-hot")
    put("submission.by_self", "0/1"); put("submission.by_opponent", "0/1")
    put("submission.progress", "0..1")
    spec["shape"] = [len(fields)]
    spec["ruleset"] = "advanced"
    spec["information"] = ("Public information only: positions, visible attempts (a shot, clinch entry, sweep or "
                           "ground-strike wind-up is seen), held transition progress, submission progress. Not "
                           "included: the opponent's submitted command for this step, hidden RNG state, AI "
                           "intentions. A feint looks like an attack startup until it is revealed. Not Markov: "
                           "e.g. buffered inputs and some timers are hidden.")
    return spec

_SPEC = observation_spec()
_NAMES = tuple(f["name"] for f in _SPEC["fields"])
_LOW = np.array([f["range"][0] for f in _SPEC["fields"]], dtype=np.float32)
_SPEC2 = observation_spec(2)
_NAMES2 = tuple(f["name"] for f in _SPEC2["fields"])
_LOW2 = np.array([f["range"][0] for f in _SPEC2["fields"]], dtype=np.float32)

def schema_for_ruleset(ruleset: str) -> int:
    if ruleset not in RULESETS: raise ValueError("ruleset must be 'legacy' or 'advanced'")
    return 2 if ruleset == "advanced" else 1

def observation_space(version: int = OBSERVATION_SCHEMA_VERSION) -> spaces.Box:
    if version == 2: return spaces.Box(_LOW2.copy(), np.ones(len(_NAMES2), dtype=np.float32), dtype=np.float32)
    if version != 1: raise ValueError("observation schema must be 1 or 2")
    return spaces.Box(_LOW.copy(), np.ones(len(_NAMES), dtype=np.float32), dtype=np.float32)

def action_space(version: int = ACTION_SCHEMA_VERSION) -> spaces.MultiDiscrete:
    if version == 2: return spaces.MultiDiscrete(ACTION_NVECS_V2)
    if version != 1: raise ValueError("action schema must be 1 or 2")
    return spaces.MultiDiscrete(ACTION_NVECS)

OBSERVATION_MODES = ("state", "rgb", "multimodal", "semantic")


@dataclass(frozen=True)
class AgentObservation:
    """Private snapshot per agent. vector and to_dict expose identical normalized fields.

    ``mode`` "state": ``vector``; "rgb": ``image`` only (``vector`` is empty, so no structured state leaks into
    an image-only policy); "multimodal": ``vector`` and ``image`` of the same post-step state; "semantic":
    ``text`` (and ``vector``, from which the text is built)."""
    vector: np.ndarray
    side: int
    image: np.ndarray | None = None
    text: str | None = None
    mode: str = "state"
    action_mask: np.ndarray | None = None   # schema 2: the public advisory mask (MatchSession.action_mask)

    def to_dict(self) -> dict[str, float]:
        if self.vector.shape[0] == 0: raise ValueError("This observation has no structured state (rgb mode)")
        names = _NAMES2 if self.vector.shape[0] == len(_NAMES2) else _NAMES
        return dict(zip(names, map(float, self.vector)))

    @property
    def schema(self) -> int:
        return 2 if self.vector.shape[0] == len(_NAMES2) else 1


def encode_observation(raw: Any, side: int, fighters: tuple[int, int], schema: int = 1) -> AgentObservation:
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
        profile = roster_entry(fighters[i])
        values.extend(profile["stats"][k]/100 for k in ("power", "speed", "stamina", "defense", "grappling"))
        values.extend(hot(profile["style"], 8))
    values.extend((data["round"]/5, data["maxRounds"]/5, data["roundTimeLeft"]/60))
    values.extend(hot(data["roundPhase"], 4))
    if schema == 2:
        adv = data.get("advanced")
        if adv is None: raise ValueError("observation schema 2 needs an advanced-ruleset match")
        attempt_index = {0: 0, 1: 1, 3: 2, 6: 3, 9: 4}          # GrappleAction -> VISIBLE_ATTEMPTS
        held_index = {0: 0, 2: 1, 5: 2, 7: 3, 8: 4}             # GrappleAction -> HELD_PROGRESS
        for i in (side, 1-side):
            f = adv["fighters"][i]
            values.extend(hot(f["stance"], 2))
            values.extend((f["stanceSwitchProgress"], f["cageDistance"] / 710, float(f["backToCage"])))
            values.extend(hot(attempt_index.get(f["attempt"], 0), 5)); values.append(f["attemptProgress"])
            values.extend(hot(held_index.get(f["heldAction"], 0), 5)); values.append(f["heldProgress"])
            values.append(f["recovery"])
            ground = adv["position"] == 2
            values.extend((float(ground and adv["top"] == i), float(ground and adv["top"] == 1 - i)))
        values.extend(hot(adv["position"], 3))
        values.append(adv["clinchControl"] if side == 0 else -adv["clinchControl"])
        values.extend(hot(adv["ground"] - 1, 5) if adv["ground"] > 0 else [0] * 5)
        values.extend(hot(adv["submission"], 3))
        active = adv["submission"] != 0
        values.extend((float(active and adv["submissionAttacker"] == side), float(active and adv["submissionAttacker"] == 1 - side)))
        values.append(adv["submissionProgress"])
        vector = np.clip(np.asarray(values, dtype=np.float32), _LOW2, 1)
        vector.flags.writeable = False
        return AgentObservation(vector, side)
    if schema != 1: raise ValueError("observation schema must be 1 or 2")
    vector = np.clip(np.asarray(values, dtype=np.float32), _LOW, 1)
    vector.flags.writeable = False
    return AgentObservation(vector, side)


def action_spec(version: int = ACTION_SCHEMA_VERSION) -> dict[str, Any]:
    """Machine-readable action contract (training vector and dict forms)."""
    if version not in (1, 2): raise ValueError("action schema must be 1 or 2")
    dims = [
        {"name": "move", "size": 3, "values": ["back (-1)", "none (0)", "forward (+1)"], "kind": "held",
         "dict_field": "moveDir (float in [-1, 1], ego-centric: + toward the opponent)"},
        {"name": "guard", "size": 2, "values": ["off", "on"], "kind": "held", "dict_field": "guard"},
        {"name": "dash", "size": 2, "values": ["off", "on"], "kind": "held", "dict_field": "fastStep"},
        {"name": "strike", "size": 12, "values": ["none"] + list(ATTACKS[1:]), "kind": "edge",
         "dict_field": "hasAttack + attack (0..10; 10 = special)"},
        {"name": "dodge", "size": 3, "values": ["none", "slip", "duck"], "kind": "edge", "dict_field": "slip / duck"},
    ]
    if version == 2:
        dims += [
            {"name": "grapple", "size": 13, "values": list(GRAPPLE_ACTIONS),
             "kind": "timed attempts start on first request; held actions act while requested",
             "dict_field": "grapple (name or integer 0..12)"},
            {"name": "stance_switch", "size": 2, "values": ["no", "switch"], "kind": "edge", "dict_field": "switchStance"},
            {"name": "feint", "size": 2, "values": ["no", "feint"], "kind": "edge",
             "dict_field": "feint (fakes the technique given by strike / attack)"},
        ]
    return {"version": version, "space": "MultiDiscrete", "nvec": [d["size"] for d in dims], "dimensions": dims,
            "noop": [1, 0, 0, 0, 0] + ([0, 0, 0] if version == 2 else []),
            "simultaneity": "both sides' actions are validated, then applied together in one 1/60 s step",
            "validation": "syntax only (shape, dtype, range, enum, finite); tactically unavailable actions are "
                          "ignored by the engine without changing state",
            "mask": None if version == 1 else "advisory per-value availability from public state "
                                              "(MatchSession.action_mask / info['action_mask']); only grapple and "
                                              "stance_switch are ever restricted"}
