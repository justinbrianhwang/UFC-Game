"""Baseline agents that need no learning library (docs/MODEL_ZOO.md "Baselines").

All of them use only the public observation (``information_access = "public_observation"``); the built-in
native AI (fixed and adaptive) is the privileged reference (``ufc_env.agents.NativeAIAgent``).
"""
from __future__ import annotations

from collections import Counter
from typing import Any

import numpy as np

from ..agents import NoopAgent
from ..schema import ACTION_NVECS, ACTION_NVECS_V2, ATTACKS


class RandomAgent(NoopAgent):
    """Uniform random action vector from the declared action space, from its own seeded stream.

    ``use_mask=True`` draws each restricted dimension (grapple, stance switch) only among the values the
    public action mask marks available (mask-aware); ``False`` ignores the mask (not mask-aware).
    """
    def __init__(self, use_mask: bool = False):
        self.use_mask = use_mask

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        self.rng = np.random.default_rng(seed)
        self.schema = int(metadata.get("action_schema", 1)) if isinstance(metadata, dict) else 1

    def act(self, observation) -> np.ndarray:
        nvec = ACTION_NVECS_V2 if self.schema == 2 else ACTION_NVECS
        mask = getattr(observation, "action_mask", None) if self.use_mask else None
        out = []
        start = 0
        for size in nvec:
            choices = np.arange(size)
            if mask is not None:
                allowed = choices[mask[start:start + size]]
                if len(allowed): choices = allowed
            out.append(int(self.rng.choice(choices)))
            start += size
        return np.asarray(out, dtype=np.int64)


def _f(d: dict, key: str, default: float = 0.0) -> float:
    return float(d.get(key, default))


def _attack_seen(d: dict) -> str | None:
    if _f(d, "opponent.phase.startup") < 0.5: return None
    for name in ATTACKS[1:]:
        if _f(d, f"opponent.attack.{name}") >= 0.5: return name
    return None


class RuleBasedAgent(NoopAgent):
    """Documented hand-written strategy on the public observation (both rulesets).

    Standing: close to 120 px, alternate jab / cross / low kick on a cadence, guard when the opponent's
    attack startup is visible, retreat when low on stamina. Advanced ruleset: shoot a takedown from 100-160 px
    every few seconds, sprawl against a visible shot, in the clinch control and knee, on the ground advance /
    strike from top and escape / stand up from the bottom, choke or armbar when legal from top, always defend
    an opponent's submission.
    """
    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        self.rng = np.random.default_rng(seed); self.t = 0

    def act(self, observation) -> dict:
        d = observation.to_dict(); self.t += 1
        if not _f(d, "round_phase.fighting"): return {}
        dist = abs(_f(d, "self.signed_distance")) * 1420
        stamina = _f(d, "self.stamina")
        if "position.standing" in d:
            if _f(d, "submission.by_opponent") >= 0.5: return {"grapple": "defend_submission"}
            if _f(d, "position.ground") >= 0.5:
                top = _f(d, "self.ground_role.top") >= 0.5
                if top:
                    if _f(d, "ground.back_control") or _f(d, "ground.mount"): return {"grapple": "choke"}
                    return {"grapple": "ground_strike" if self.t % 3 == 0 else "control"}
                return {"grapple": "stand_up" if _f(d, "ground.full_guard") or _f(d, "ground.half_guard") else "escape",
                        "guard": _f(d, "opponent.attempt.ground_strike") >= 0.5}
            if _f(d, "position.clinch") >= 0.5:
                if self.t % 12 == 0: return {"hasAttack": True, "attack": 9, "grapple": "control"}
                return {"grapple": "control"}
            if _f(d, "opponent.attempt.takedown") >= 0.5: return {"grapple": "defend_takedown"}
            if 100 < dist < 160 and stamina > 0.4 and self.t % 180 == 0: return {"grapple": "takedown"}
        if _attack_seen(d): return {"guard": True}
        if stamina < 0.2: return {"moveDir": -1, "guard": True}
        if dist > 125: return {"moveDir": 1}
        cycle = self.t % 30
        if cycle in (0, 10, 20):
            return {"hasAttack": True, "attack": {0: 0, 10: 1, 20: 5}[cycle]}
        return {}


class PublicAdaptiveAgent(RuleBasedAgent):
    """Rule-based strategy that adapts to the opponent's observed habits (public observation only).

    It counts the opponent's visible attack startups by technique and visible takedown attempts during the
    current match (reset every episode) and shifts its responses: frequent head strikes -> duck instead of
    guard; frequent low kicks -> step back out of range when one starts; frequent takedown attempts ->
    sprawl readiness when the opponent is in range; a passive opponent -> more pressure. Adaptation is
    hand-coded behaviour, not a learned model.
    """
    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        super().reset(seed, metadata)
        self.seen: Counter = Counter(); self.shots = 0; self.prev_startup = False; self.prev_shot = False

    def act(self, observation) -> dict:
        d = observation.to_dict()
        attack = _attack_seen(d)
        if attack and not self.prev_startup: self.seen[attack] += 1
        self.prev_startup = attack is not None
        shot = _f(d, "opponent.attempt.takedown") >= 0.5
        if shot and not self.prev_shot: self.shots += 1
        self.prev_shot = shot
        total = sum(self.seen.values())
        dist = abs(_f(d, "self.signed_distance")) * 1420
        if attack and total >= 4 and _f(d, "position.standing", 1.0) >= 0.5:
            head = sum(self.seen[a] for a in ("jab", "cross", "hook", "uppercut", "high_kick")) / total
            if attack == "low_kick" and self.seen["low_kick"] / total > 0.3: return {"moveDir": -1}
            if head > 0.6 and attack in ("jab", "cross", "hook", "high_kick"): return {"duck": True}
        if self.shots >= 2 and dist < 175 and _f(d, "position.standing", 1.0) >= 0.5 and not attack:
            return {"grapple": "defend_takedown"}
        action = super().act(observation)
        if total < 3 and self.t > 600 and dist > 125: action = {"moveDir": 1, "fastStep": True}
        return action


class SwitchingAgent(NoopAgent):
    """Plays policy ``first`` until control step ``switch_step``, then policy ``second`` (adaptation scenarios).

    Both policies are reset at the episode start with independent seeds derived from this agent's seed; the
    second policy starts from that reset state (no carry-over of the first policy's internal state). The switch
    happens at a fixed step chosen in advance, never in reaction to the outcome. ``switch_log`` records it.
    Privileged sub-policies (native AI) are bound to the environment like the native agent itself.
    """
    def __init__(self, first: dict, second: dict, switch_step: int = 1800):
        from ..agents import load_agent
        if not 1 <= switch_step <= 10_000_000: raise ValueError("switch_step must be positive")
        self.first, self.second = load_agent(dict(first)), load_agent(dict(second))
        self.switch_step = switch_step
        self.privileged = any(getattr(a, "privileged", False) for a in (self.first, self.second))
        self.specs = (first, second)

    def bind_env(self, env, side, fighter):
        for a in (self.first, self.second):
            if getattr(a, "privileged", False): a.bind_env(env, side, fighter)

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        seeds = np.random.SeedSequence(int(seed)).spawn(2)
        self.first.reset(int(seeds[0].generate_state(1, dtype=np.uint64)[0]), metadata)
        self.second.reset(int(seeds[1].generate_state(1, dtype=np.uint64)[0]), metadata)
        self.t = 0; self.switch_log = []

    def act(self, observation):
        self.t += 1
        if self.t == self.switch_step + 1: self.switch_log.append({"step": self.switch_step})
        return (self.first if self.t <= self.switch_step else self.second).act(observation)

    def close(self) -> None:
        self.first.close(); self.second.close()


class CatalogueRandomAgent(NoopAgent):
    """Uniform random choice among the discrete catalogue entries (the DQN action set): the matched-action-track
    counterpart of a catalogue policy."""
    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        from .catalogue import action_table
        self.rng = np.random.default_rng(seed)
        self.table = action_table(int(metadata.get("action_schema", 1)) if isinstance(metadata, dict) else 1)

    def act(self, observation) -> np.ndarray:
        return self.table[int(self.rng.integers(len(self.table)))].copy()
