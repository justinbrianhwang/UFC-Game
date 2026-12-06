"""Versioned rewards; match outcomes remain independent of episode return."""
from dataclasses import asdict, dataclass
import math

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
