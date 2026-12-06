"""Two external models against each other, each on its own connection (as two separate programs would).

    ufc-server --port 8765          # or: UFC_Championship --live --live-port 8765
    python examples/live_two_models.py --port 8765

The first client creates the match and keeps side 0; it hands the side-1 token to the second client,
which attaches. The server applies a step only when both actions for that step have arrived, both
computed from the same pre-action observation; a slow model makes the other one wait, never act twice.
"""
from __future__ import annotations

import argparse
import json
import threading

from ufc_env.agents import ScriptedAgent
from ufc_env.client import SimulationClient
from ufc_env.schema import encode_observation


def run_side(port, session, token, side, agent, results):
    """The second program: attach with its token and play its side until the episode ends."""
    with SimulationClient(port=port, name=f"model-{side}") as client:
        match = client.attach(session, token, name=f"{type(agent).__name__} (side {side})")
        state = match.observe()                            # already reset by the owner
        match.raw, match.stats, match.step_index, match.category = state["observation"], state["stats"], state["step"], state["category"]
        agent.reset(0, {"side": side})
        observation = encode_observation(state["observation"], side, match.fighters)
        while not match.done:
            t = match.step({f"fighter_{side}": agent.act(observation)})
            observation = t.observations[f"fighter_{side}"]
        results[side] = match.result()


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", type=int, default=8765); p.add_argument("--seed", type=int, default=7)
    a = p.parse_args(argv)
    results = {}
    with SimulationClient(port=a.port, name="model-0") as owner:
        match = owner.create_match(2, 6, controllers=("external", "external"), claim=(True, False),
                                   names=("ScriptedAgent cadence 15", "ScriptedAgent cadence 22"))
        observations = match.reset(a.seed)
        other = threading.Thread(target=run_side, args=(a.port, match.id, match.side_tokens[1], 1, ScriptedAgent(22), results))
        other.start()
        agent = ScriptedAgent(15); agent.reset(match.seeds["policies"][0], {"side": 0})
        while not match.done:
            observations = match.step({"fighter_0": agent.act(observations["fighter_0"])}).observations
        other.join()
        print(json.dumps({"steps": match.step_index, "category": match.category, "result": match.result(),
                          "side_1_saw": results.get(1)}, indent=1))
        match.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
