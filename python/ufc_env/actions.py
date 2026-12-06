"""Validate syntax, not tactical legality: the C++ core owns buffering and stamina rules."""
from __future__ import annotations
from collections.abc import Mapping
import numbers
from typing import Any
import numpy as np
from . import _core
from .schema import ACTION_NVECS

class InvalidActionError(ValueError):
    """An action has the wrong shape, type, range, or enum value."""

_FIELDS = ("moveDir", "fastStep", "guard", "slip", "duck", "hasAttack", "attack", "special")

def validate_action(action: Any) -> _core.FighterCommand:
    """Copy an ego-centric dict/command or decode [move,guard,dash,strike,dodge]."""
    try:
        if isinstance(action, _core.FighterCommand):
            data = {k: getattr(action, k) for k in _FIELDS}
        elif isinstance(action, Mapping):
            if set(action) - set(_FIELDS): raise InvalidActionError("Unknown action field")
            data = dict(action)
        else:
            arr = np.asarray(action)
            if arr.shape != (5,) or arr.dtype.kind not in "iu":
                raise InvalidActionError("Training action must be an integer vector of length 5")
            if np.any(arr < 0) or np.any(arr >= ACTION_NVECS): raise InvalidActionError("Action index out of range")
            move, guard, dash, strike, dodge = map(int, arr)
            data = {"moveDir": move-1, "guard": guard, "fastStep": dash, "hasAttack": strike > 0,
                    "attack": max(0, strike-1), "slip": dodge == 1, "duck": dodge == 2}
        out = _core.FighterCommand()
        for key, value in data.items():
            if key == "moveDir":
                if not isinstance(value, numbers.Real) or not np.isfinite(value) or not -1 <= value <= 1:
                    raise InvalidActionError("moveDir must be finite and in [-1,1]")
                out.moveDir = float(value)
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

def to_native(action: Any, facing: int) -> _core.FighterCommand:
    """Use facing from the same pre-action observation for both submissions."""
    cmd = validate_action(action)
    cmd.moveDir *= facing
    return cmd
