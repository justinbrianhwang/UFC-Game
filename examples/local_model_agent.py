"""Plug a LOCAL language model into a match through the strict output parser (ufc_env.llm).

    python examples/local_model_agent.py [--every 6]

The default "model" is KeywordModel, a deterministic scripted stand-in (not a language model) that shows the
interface. To use your own local model, pass any callable `model(inputs) -> str` to LocalModelPolicy, e.g. a
function that sends inputs["text"] (and inputs["image"] for a vision model) to a model you run yourself and
returns its reply. Nothing is downloaded; no commercial API is involved. Model output is parsed into an action
and never executed.
"""
import argparse
import json

from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession
from ufc_env.llm import KeywordModel, LocalModelPolicy


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--every", type=int, default=6)
    a = ap.parse_args()
    policy = LocalModelPolicy(KeywordModel(), every=a.every, timeout=2.0)
    s = MatchSession(7, 1, agents=(policy, NativeAIAgent("Easy")), ruleset="advanced", observation_mode="semantic",
                     max_steps=20000)
    s.reset(7)
    while s.category == "running": s.step()
    lat = policy.stats.pop("latencies")
    print(json.dumps({"category": s.category, "result": s.native.result(), "model_calls": policy.stats,
                      "mean_latency_ms": 1000 * sum(lat) / max(1, len(lat)), "grappling": s.native.grappling(0)}, indent=1))
    policy.close()


if __name__ == "__main__":
    main()
