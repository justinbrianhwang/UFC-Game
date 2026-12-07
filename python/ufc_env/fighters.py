"""Custom fictional fighters (docs/CUSTOM_FIGHTERS.md).

    idx = register_fighter("examples/fighters/kai_storm.json")      # or a dict
    MatchSession(idx, 1, ruleset="advanced")

Definitions are validated by the C++ core (``format = "ufc-fighter-1"``): bounded stats, a known archetype, a
look, and a special built from existing techniques. No code, file paths or downloads are taken from a definition;
painted sprites, if wanted, go in ``assets/fighters/<id>/`` (the id allows only a-z, 0-9 and _). Roster indices of
custom fighters (8, 9, ...) are local to the process: refer to custom fighters by id in configurations, and use the
fingerprint (SHA-256 of the canonical definition) for provenance.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
from typing import Any

from . import _core

MAX_BYTES = 16 * 1024


def _text(definition: str | Path | dict[str, Any]) -> str:
    if isinstance(definition, dict): return json.dumps(definition)
    path = Path(definition)
    if path.suffix.lower() != ".json": raise ValueError("custom fighter files must be .json")
    if path.stat().st_size > MAX_BYTES: raise ValueError("custom fighter definition larger than 16 KiB")
    return path.read_text(encoding="utf-8")


def register_fighter(definition: str | Path | dict[str, Any]) -> int:
    """Validate and register; returns the roster index (the same content returns the same index)."""
    return int(_core.register_fighter(_text(definition)))


def describe(index: int) -> dict:
    """Canonical definition, fingerprints and the standard/experimental class of a custom fighter."""
    d = dict(_core.custom_fighter(index))
    d["sha256"] = hashlib.sha256(d["canonical"].encode("utf-8")).hexdigest()
    d["definition"] = json.loads(d["canonical"])
    d["preset_class"] = "standard" if d["balanced"] else "experimental"
    return d


def index_of(fighter: int | str) -> int:
    """Roster index for a built-in or registered custom fighter given by index or id."""
    if isinstance(fighter, int): return fighter
    for i, p in enumerate(_core.roster()):
        if p["id"] == fighter: return i
    raise ValueError(f"Unknown fighter {fighter!r} (register custom fighters first)")


def ensure_registered(paths: list[str]) -> dict[str, str]:
    """Register every definition file of a configuration in this process; returns id -> sha256."""
    out = {}
    for p in paths:
        idx = register_fighter(p)
        d = describe(idx)
        out[d["definition"]["id"]] = d["sha256"]
    return out
