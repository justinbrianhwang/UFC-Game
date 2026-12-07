"""Semantic observations: a deterministic English description built only from the public observation fields
(schema 1 or 2) of one side - nothing the numeric observation does not already contain. Intended for optional
researcher-supplied local language models (see ``ufc_env.llm``). See docs/MULTIMODAL_AGENTS.md.
"""
from __future__ import annotations

SEMANTIC_SCHEMA_VERSION = 1
_STATES = ("idle", "walking", "attacking", "guarding", "dodging", "hit_stun", "knockdown", "knockout", "victory")
_ATTACKS = ("jab", "cross", "hook", "uppercut", "body_punch", "low_kick", "middle_kick", "high_kick", "takedown", "clinch", "special")
_GROUND = ("full_guard", "half_guard", "side_control", "mount", "back_control")


def _one_hot(d: dict, prefix: str, names) -> str | None:
    for n in names:
        if d.get(f"{prefix}{n}", 0.0) >= 0.5: return n
    return None


def _fighter(d: dict, who: str) -> str:
    state = _one_hot(d, f"{who}.state.", _STATES) or "idle"
    parts = [f"health {d[f'{who}.health'] * 100:.0f}", f"stamina {d[f'{who}.stamina'] * 100:.0f}", state.replace("_", " ")]
    phase = _one_hot(d, f"{who}.phase.", ("startup", "active", "recovery"))
    attack = _one_hot(d, f"{who}.attack.", _ATTACKS)
    if phase and attack: parts.append(f"{attack.replace('_', ' ')} ({phase})")
    if f"{who}.stance.southpaw" in d:
        parts.append("southpaw" if d[f"{who}.stance.southpaw"] >= 0.5 else "orthodox")
        if d[f"{who}.stance_switch_progress"] > 0: parts.append("switching stance")
        attempt = _one_hot(d, f"{who}.attempt.", ("clinch_enter", "takedown", "sweep", "ground_strike"))
        if attempt: parts.append(f"attempting {attempt.replace('_', ' ')} ({d[f'{who}.attempt_progress'] * 100:.0f}%)")
        held = _one_hot(d, f"{who}.held.", ("disengage", "control", "escape", "stand_up"))
        if held: parts.append(f"working {held.replace('_', ' ')} ({d[f'{who}.held_progress'] * 100:.0f}%)")
        if d[f"{who}.back_to_cage"] >= 0.5: parts.append("back to the cage")
    return ", ".join(parts)


def describe(observation) -> str:
    """Text for an ``AgentObservation`` (or its ``to_dict()``) of schema 1 or 2."""
    d = observation if isinstance(observation, dict) else observation.to_dict()
    distance = abs(d["self.signed_distance"]) * 1420
    lines = [f"Round {round(d['round'] * 5)} of {round(d['max_rounds'] * 5)}, {d['round_time_left'] * 60:.1f} s left.",
             f"Distance {distance:.0f} px.", f"You: {_fighter(d, 'self')}.", f"Opponent: {_fighter(d, 'opponent')}."]
    if "position.standing" in d:
        pos = _one_hot(d, "position.", ("standing", "clinch", "ground")) or "standing"
        if pos == "clinch":
            c = d["clinch_control"]
            lines.append("Position: clinch, " + ("you control it." if c > 0.3 else "opponent controls it." if c < -0.3 else "neutral."))
        elif pos == "ground":
            ground = (_one_hot(d, "ground.", _GROUND) or "full_guard").replace("_", " ")
            lines.append(f"Position: ground, you are {'on top' if d['self.ground_role.top'] >= 0.5 else 'on the bottom'} in {ground}.")
        else:
            lines.append("Position: standing.")
        sub = _one_hot(d, "submission.", ("choke", "armbar"))
        if sub:
            who = "you are applying" if d["submission.by_self"] >= 0.5 else "the opponent is applying"
            lines.append(f"Submission: {who} a {sub} ({d['submission.progress'] * 100:.0f}%).")
    return " ".join(lines)
