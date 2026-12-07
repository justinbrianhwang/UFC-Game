"""Versioned rewards; match outcomes remain independent of episode return.

``reward_v1`` (Legacy, unchanged) and ``reward_v2`` (advanced ruleset). See docs/REWARD_DESIGN.md.
"""
from __future__ import annotations
from dataclasses import asdict, dataclass
import math
from typing import Any

@dataclass(frozen=True)
class RewardConfig:
    version: str = "reward_v1"
    win: float = 1.0
    loss: float = -1.0
    draw: float = 0.0
    damage_dealt: float = 0.0
    damage_taken: float = 0.0
    knockdowns: float = 0.0
    stamina: float = 0.0

    def __post_init__(self) -> None:
        if self.version != "reward_v1": raise ValueError("Unknown reward version")
        if not all(math.isfinite(v) for k, v in asdict(self).items() if k != "version"):
            raise ValueError("Reward weights must be finite")

    def to_dict(self) -> dict:
        return asdict(self)

    def transition(self, before: dict, after: dict, stamina_delta: float, winner: int, side: int, terminal: bool) -> float:
        value = (self.damage_dealt * (after["damage_dealt"] - before["damage_dealt"])
                 + self.damage_taken * (after["damage_taken"] - before["damage_taken"])
                 + self.knockdowns * (after["knockdowns"] - before["knockdowns"])
                 + self.stamina * stamina_delta)
        if terminal: value += self.draw if winner == -1 else self.win if winner == side else self.loss
        return float(value)


# Positional potential from the observer's point of view (top +, bottom -).
GROUND_POSITION_VALUE = {1: 0.2, 2: 0.4, 3: 0.6, 4: 0.8, 5: 1.0}   # full, half, side, mount, back
CLINCH_CONTROL_VALUE = 0.3


def positional_potential(advanced: dict | None, side: int) -> float:
    """Public-state potential in [-1, 1]: ground role and position, or clinch control."""
    if not advanced: return 0.0
    if advanced["position"] == 2 and advanced["top"] in (0, 1):
        value = GROUND_POSITION_VALUE.get(advanced["ground"], 0.0)
        return value if advanced["top"] == side else -value
    if advanced["position"] == 1:
        control = advanced["clinchControl"] if side == 0 else -advanced["clinchControl"]
        return CLINCH_CONTROL_VALUE * control
    return 0.0


def submission_potential(advanced: dict | None, side: int) -> float:
    """Own active submission progress minus the opponent's, in [-1, 1]."""
    if not advanced or advanced["submission"] == 0: return 0.0
    progress = float(advanced["submissionProgress"])
    return progress if advanced["submissionAttacker"] == side else -progress


@dataclass(frozen=True)
class AdvancedRewardConfig:
    """``reward_v2``: terminal outcome, optional actual-damage terms (as ``reward_v1``) and optional
    potential-based shaping of position and submission progress.

    Shaping term per step: ``gamma * Phi(s') - Phi(s)`` with ``Phi = position * positional_potential +
    submission * submission_potential`` computed from public state for the receiving side, and
    ``Phi(terminal) = 0`` on natural termination. With ``gamma = 1`` the shaping of a terminated episode
    sums to ``-Phi(s_0)`` (= 0: every match starts standing), so cycling positions or re-starting
    submissions cannot farm reward; it only redistributes reward in time. On truncation ``Phi`` is not
    zeroed (bootstrapping handles the tail). The terminal outcome is added exactly once.
    """
    version: str = "reward_v2"
    win: float = 1.0
    loss: float = -1.0
    draw: float = 0.0
    damage_dealt: float = 0.0
    damage_taken: float = 0.0
    knockdowns: float = 0.0
    stamina: float = 0.0
    position: float = 0.0
    submission: float = 0.0
    gamma: float = 1.0

    def __post_init__(self) -> None:
        if self.version != "reward_v2": raise ValueError("Unknown reward version")
        if not all(math.isfinite(v) for k, v in asdict(self).items() if k != "version"):
            raise ValueError("Reward weights must be finite")
        if not 0.0 < self.gamma <= 1.0: raise ValueError("gamma must be in (0, 1]")

    def to_dict(self) -> dict:
        return asdict(self)

    def potential(self, advanced: dict | None, side: int) -> float:
        return self.position * positional_potential(advanced, side) + self.submission * submission_potential(advanced, side)

    def components(self, before: dict, after: dict, stamina_delta: float, winner: int, side: int, terminal: bool,
                   adv_before: dict | None, adv_after: dict | None) -> dict[str, float]:
        out = {"damage_dealt": self.damage_dealt * (after["damage_dealt"] - before["damage_dealt"]),
               "damage_taken": self.damage_taken * (after["damage_taken"] - before["damage_taken"]),
               "knockdowns": self.knockdowns * (after["knockdowns"] - before["knockdowns"]),
               "stamina": self.stamina * stamina_delta,
               "terminal": (self.draw if winner == -1 else self.win if winner == side else self.loss) if terminal else 0.0}
        phi_after = 0.0 if terminal else self.potential(adv_after, side)
        out["shaping"] = self.gamma * phi_after - self.potential(adv_before, side)
        return {k: float(v) for k, v in out.items()}

    def transition(self, before: dict, after: dict, stamina_delta: float, winner: int, side: int, terminal: bool,
                   adv_before: dict | None = None, adv_after: dict | None = None) -> float:
        return float(sum(self.components(before, after, stamina_delta, winner, side, terminal, adv_before, adv_after).values()))


def reward_from_dict(data: dict[str, Any] | None, ruleset: str = "legacy"):
    """Build the reward configuration a dict describes (``version`` selects the class)."""
    data = dict(data or {})
    version = data.get("version", "reward_v2" if ruleset == "advanced" else "reward_v1")
    if version == "reward_v1": return RewardConfig(**data)
    if version == "reward_v2":
        if ruleset != "advanced": raise ValueError("reward_v2 needs the advanced ruleset")
        data["version"] = "reward_v2"
        return AdvancedRewardConfig(**data)
    raise ValueError("Unknown reward version")
