"""Bounded discrete action catalogues (for DQN and the matched-action comparison track).

Ordinary DQN needs a Discrete action space. A catalogue maps each index to one MultiDiscrete action vector
of the action schema. Everything not listed is unavailable to a catalogue policy; results of catalogue
policies are compared with other policies only on the matched track (both restricted to the same catalogue).
"""
from __future__ import annotations

import numpy as np

from ..schema import ACTION_NVECS, ACTION_NVECS_V2, ATTACKS, GRAPPLE_ACTIONS

CATALOGUE_VERSION = 1
_STRIKE = {name: i for i, name in enumerate(ATTACKS)}      # 0 none, 1 jab ... 11 special
_GRAPPLE = {name: i for i, name in enumerate(GRAPPLE_ACTIONS)}

# (name, move, guard, dash, strike, dodge, grapple)   move: 0 back, 1 none, 2 forward
_LEGACY = [
    ("noop", 1, 0, 0, "none", 0, "none"),
    ("forward", 2, 0, 0, "none", 0, "none"),
    ("back", 0, 0, 0, "none", 0, "none"),
    ("dash_forward", 2, 0, 1, "none", 0, "none"),
    ("guard", 1, 1, 0, "none", 0, "none"),
    ("guard_back", 0, 1, 0, "none", 0, "none"),
    ("jab", 1, 0, 0, "jab", 0, "none"),
    ("cross", 1, 0, 0, "cross", 0, "none"),
    ("hook", 1, 0, 0, "hook", 0, "none"),
    ("uppercut", 1, 0, 0, "uppercut", 0, "none"),
    ("body_punch", 1, 0, 0, "body_punch", 0, "none"),
    ("low_kick", 1, 0, 0, "low_kick", 0, "none"),
    ("middle_kick", 1, 0, 0, "middle_kick", 0, "none"),
    ("high_kick", 1, 0, 0, "high_kick", 0, "none"),
    ("forward_jab", 2, 0, 0, "jab", 0, "none"),
    ("slip", 1, 0, 0, "none", 1, "none"),
    ("duck", 1, 0, 0, "none", 2, "none"),
    ("special", 1, 0, 0, "special", 0, "none"),
]
_ADVANCED = [
    ("clinch_enter", 1, 0, 0, "none", 0, "clinch_enter"),
    ("takedown", 1, 0, 0, "none", 0, "takedown"),
    ("defend_takedown", 1, 0, 0, "none", 0, "defend_takedown"),
    ("disengage", 1, 0, 0, "none", 0, "disengage"),
    ("control", 1, 0, 0, "none", 0, "control"),
    ("sweep", 1, 0, 0, "none", 0, "sweep"),
    ("escape", 1, 0, 0, "none", 0, "escape"),
    ("stand_up", 1, 0, 0, "none", 0, "stand_up"),
    ("ground_strike", 1, 0, 0, "none", 0, "ground_strike"),
    ("guard_on_ground", 1, 1, 0, "none", 0, "none"),
    ("choke", 1, 0, 0, "none", 0, "choke"),
    ("armbar", 1, 0, 0, "none", 0, "armbar"),
    ("defend_submission", 1, 0, 0, "none", 0, "defend_submission"),
    ("clinch_knee", 1, 0, 0, "clinch", 0, "control"),
]
OMITTED = ("combinations of movement with most strikes", "dash with strikes", "stance switches", "feints",
           "guard while striking", "strikes combined with grappling except clinch_knee")


def catalogue(schema: int) -> list[str]:
    return [row[0] for row in (_LEGACY + (_ADVANCED if schema == 2 else []))]


def action_table(schema: int) -> np.ndarray:
    """Array (n, len(nvec)) of MultiDiscrete action vectors, one per catalogue entry."""
    rows = _LEGACY + (_ADVANCED if schema == 2 else [])
    out = []
    for _, move, guard, dash, strike, dodge, grapple in rows:
        v = [move, guard, dash, _STRIKE[strike], dodge]
        if schema == 2: v += [_GRAPPLE[grapple], 0, 0]
        out.append(v)
    table = np.asarray(out, dtype=np.int64)
    nvec = np.asarray(ACTION_NVECS_V2 if schema == 2 else ACTION_NVECS)
    assert np.all(table >= 0) and np.all(table < nvec)
    return table


def spec(schema: int) -> dict:
    return {"version": CATALOGUE_VERSION, "action_schema": schema, "size": len(catalogue(schema)),
            "noop_index": 0, "entries": catalogue(schema), "vectors": action_table(schema).tolist(),
            "omitted": list(OMITTED), "mask_semantics": "not consumed by SB3 DQN; masked choices are tactical no-ops"}


def catalogue_mask(full_mask: np.ndarray | None, schema: int) -> np.ndarray:
    """Availability of every catalogue entry from the session's per-value action mask (advisory)."""
    table = action_table(schema)
    if full_mask is None: return np.ones(len(table), dtype=bool)
    nvec = ACTION_NVECS_V2 if schema == 2 else ACTION_NVECS
    offsets = np.concatenate([[0], np.cumsum(nvec)[:-1]])
    return np.array([all(full_mask[offsets[d] + row[d]] for d in range(len(nvec))) for row in table])
