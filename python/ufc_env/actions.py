"""Validate syntax, not tactical legality: the C++ core owns buffering and stamina rules."""
from __future__ import annotations
from collections.abc import Mapping
import numbers
from typing import Any
import numpy as np
from . import _core
from .schema import ACTION_NVECS, ACTION_NVECS_V2, GRAPPLE_ACTIONS

class InvalidActionError(ValueError):
    """An action has the wrong shape, type, range, or enum value."""

_FIELDS = ("moveDir", "fastStep", "guard", "slip", "duck", "hasAttack", "attack", "special")
_FIELDS_V2 = _FIELDS + ("switchStance", "feint", "grapple")

def _grapple(value: Any) -> _core.GrappleAction:
    if isinstance(value, _core.GrappleAction): value = int(value)
    if isinstance(value, str):
        if value not in GRAPPLE_ACTIONS: raise InvalidActionError(f"Unknown grapple action {value!r}")
        value = GRAPPLE_ACTIONS.index(value)
    if not isinstance(value, numbers.Integral) or isinstance(value, (bool, np.bool_)) or not 0 <= value < len(GRAPPLE_ACTIONS):
        raise InvalidActionError("grapple must be a GrappleAction, its name or an integer 0..12")
    return _core.GrappleAction(int(value))

def validate_action(action: Any, schema: int = 1) -> _core.FighterCommand:
    """Copy an ego-centric dict/command or decode a training vector.

    Schema 1: [move, guard, dash, strike, dodge]. Schema 2 adds [grapple, stance_switch, feint]; a feint
    fakes the technique selected by ``strike`` (a feint with no strike, or of a grappling technique, is a
    tactical no-op in the engine, not an error). Validation is syntactic; tactical legality (position,
    stamina, cooldowns) belongs to the C++ core, which ignores unavailable actions without changing state.
    """
    if schema not in (1, 2): raise InvalidActionError("action schema must be 1 or 2")
    fields = _FIELDS_V2 if schema == 2 else _FIELDS
    try:
        if isinstance(action, _core.FighterCommand):
            data = {k: getattr(action, k) for k in fields}
        elif isinstance(action, Mapping):
            if set(action) - set(fields):
                extra = set(action) - set(fields)
                raise InvalidActionError(f"Unknown action field(s) {sorted(extra)} for action schema {schema}")
            data = dict(action)
        else:
            arr = np.asarray(action)
            nvec = ACTION_NVECS_V2 if schema == 2 else ACTION_NVECS
            if arr.shape != (len(nvec),) or arr.dtype.kind not in "iu":
                raise InvalidActionError(f"Training action must be an integer vector of length {len(nvec)}")
            if np.any(arr < 0) or np.any(arr >= nvec): raise InvalidActionError("Action index out of range")
            move, guard, dash, strike, dodge = map(int, arr[:5])
            data = {"moveDir": move-1, "guard": guard, "fastStep": dash, "hasAttack": strike > 0,
                    "attack": max(0, strike-1), "slip": dodge == 1, "duck": dodge == 2}
            if schema == 2:
                data.update({"grapple": int(arr[5]), "switchStance": int(arr[6]), "feint": int(arr[7])})
                if data["feint"]: data["hasAttack"] = False   # the strike index names the faked technique
        out = _core.FighterCommand()
        for key, value in data.items():
            if key == "moveDir":
                if not isinstance(value, numbers.Real) or not np.isfinite(value) or not -1 <= value <= 1:
                    raise InvalidActionError("moveDir must be finite and in [-1,1]")
                out.moveDir = float(value)
            elif key == "grapple":
                out.grapple = _grapple(value)
            elif key == "attack":
                if isinstance(value, _core.AttackType): value = int(value)
                if not isinstance(value, numbers.Integral) or isinstance(value, (bool, np.bool_)) or not 0 <= value < 11:
                    raise InvalidActionError("attack must be an AttackType or integer 0..10")
                out.attack = _core.AttackType(int(value))
            else:
                if not isinstance(value, (bool, np.bool_, numbers.Integral)) or value not in (0, 1):
                    raise InvalidActionError(f"{key} must be boolean or 0/1")
                setattr(out, key, bool(value))
        return out
    except InvalidActionError:
        raise
    except (TypeError, ValueError, OverflowError) as exc:
        raise InvalidActionError(str(exc)) from exc

def to_native(action: Any, facing: int, schema: int = 1) -> _core.FighterCommand:
    """Use facing from the same pre-action observation for both submissions."""
    cmd = validate_action(action, schema)
    cmd.moveDir *= facing
    return cmd
