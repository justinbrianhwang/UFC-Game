"""Control a live match from Python: your agent on side 0 against the server's native AI on side 1.

1. Start a server (one of):
       ufc-server --port 8765                         # headless
       UFC_Championship --live --live-port 8765        # inside the game window (watch the match)
2. Run:
       python examples/live_agent.py --port 8765 --opponent native:Hard --seed 42

The agent below only sees the public schema-1 observation. Swap in any object with reset/act/close
(e.g. ``ufc_env.agents.SB3PolicyAgent``) to control a fighter with your own model.
"""
from __future__ import annotations

import argparse
import json

from ufc_env.client import SimulationClient, play_live_match


class PressureAgent:
    """Walk forward; throw a cross when close and the opponent is not guarding; guard when hurt."""

    def reset(self, seed, metadata):
        self.tick = 0

    def act(self, observation):
        d = observation.to_dict()
        self.tick += 1
        if not d["round_phase.fighting"]:
            return [1, 0, 0, 0, 0]                         # [move, guard, dash, strike, dodge]
        close = abs(d["self.signed_distance"]) * 1420 < 150
        hurt = d["self.health"] < 0.35
        if hurt and d["opponent.phase.startup"]:
            return [1, 1, 0, 0, 0]                         # guard against the incoming attack
        if close and self.tick % 12 == 0:
            return [1, 0, 0, 2 if not d["opponent.guarding"] else 5, 0]   # cross, or body punch on a guard
        return [2 if not close else 1, 0, 0, 0, 0]

    def close(self):
        pass


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", default="127.0.0.1"); p.add_argument("--port", type=int, default=8765)
    p.add_argument("--opponent", default="native:Hard", help='"native:Easy|Normal|Hard|Champion[:adaptive]"')
    p.add_argument("--fighter-a", type=int, default=0); p.add_argument("--fighter-b", type=int, default=1)
    p.add_argument("--seed", type=int, default=42); p.add_argument("--record", action="store_true",
                                                                 help="record a trace (server needs --trace-dir)")
    a = p.parse_args(argv)
    with SimulationClient(a.host, a.port) as client:
        match = client.create_match(a.fighter_a, a.fighter_b, controllers=("external", a.opponent),
                                    names=("PressureAgent (Python)", a.opponent), record=a.record)
        summary = play_live_match(match, {"fighter_0": PressureAgent()}, seed=a.seed)
        summary["trace"] = match.last_transition.info["trace"] if match.last_transition else None
        match.close()
    print(json.dumps(summary, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
