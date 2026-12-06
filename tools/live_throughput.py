"""Steps per second of the same scripted match in-process (MatchSession) and over the local live
protocol (ufc-server in another process, one client), for documentation of the protocol overhead.

    python tools/live_throughput.py [--steps 3000]
"""
from __future__ import annotations

import argparse
import json
import platform
import subprocess
import sys
import time

from ufc_env.agents import NativeAIAgent, ScriptedAgent
from ufc_env.client import SimulationClient
from ufc_env.core import MatchSession


def main(argv=None) -> int:
    p = argparse.ArgumentParser(); p.add_argument("--steps", type=int, default=3000)
    a = p.parse_args(argv)
    session = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent("Hard")), max_steps=a.steps)
    session.reset(7); start = time.perf_counter()
    while session.category == "running": session.step()
    local = session.steps / (time.perf_counter() - start); session.close()

    server = subprocess.Popen([sys.executable, "-m", "ufc_env.server", "--port", "0"], stdout=subprocess.PIPE, text=True)
    port = int(server.stdout.readline().split("127.0.0.1:")[1].split()[0])
    try:
        with SimulationClient(port=port) as c:
            m = c.create_match(0, 1, controllers=("external", "native:Hard"), max_steps=a.steps)
            obs = m.reset(7); agent = ScriptedAgent(); agent.reset(m.seeds["policies"][0], {})
            start = time.perf_counter()
            while not m.done:
                obs = m.step({"fighter_0": agent.act(obs["fighter_0"])}).observations
            live = m.step_index / (time.perf_counter() - start)
    finally:
        server.terminate(); server.wait(timeout=20); server.stdout.close()
    print(json.dumps({"platform": platform.platform(), "python": platform.python_version(), "steps": a.steps,
                      "in_process_steps_per_second": round(local, 1), "live_protocol_steps_per_second": round(live, 1),
                      "live_real_time_factor": round(live / 60, 1)}, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
