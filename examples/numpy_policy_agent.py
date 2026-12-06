"""Adapter example for a model that is not PyTorch / Stable-Baselines3: a linear policy stored as .npz.

Any framework works the same way: implement ``reset(seed, metadata)``, ``act(observation)`` and
``close()``, load your weights in ``__init__``, and reference the class as ``module:Class``. The combat
engine is never modified. Plug-in modules and weight files are trusted local code and data.

    python examples/numpy_policy_agent.py --write-demo-weights runs/linear.npz
    ufc-models register linear-demo --class numpy_policy_agent:LinearPolicyAgent \\
        --checkpoint runs/linear.npz --algorithm linear --version 0.1      # run from examples/ (or put it on PYTHONPATH)

Evaluation configuration: ``[agents.linear] model = "linear-demo"`` or
``class = "numpy_policy_agent:LinearPolicyAgent"`` with ``checkpoint = "runs/linear.npz"``.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np

from ufc_env.schema import ACTION_NVECS, observation_spec


class LinearPolicyAgent:
    privileged = False                      # reads only the public observation
    carries_state_across_matches = False

    def __init__(self, checkpoint: str):
        data = np.load(checkpoint)
        self.weights = [data[f"w{i}"] for i in range(len(ACTION_NVECS))]   # one (n_obs, n_choices) matrix per head
        if self.weights[0].shape[0] != observation_spec()["shape"][0]:
            raise ValueError("Weights do not match observation schema 1")

    def reset(self, seed, metadata):
        pass

    def act(self, observation):
        x = observation.vector.astype(np.float64)
        return np.array([int(np.argmax(x @ w)) for w in self.weights])     # schema-1 MultiDiscrete action

    def close(self):
        pass


def main(argv=None) -> int:
    p = argparse.ArgumentParser(); p.add_argument("--write-demo-weights", required=True)
    a = p.parse_args(argv)
    rng = np.random.default_rng(0); n = observation_spec()["shape"][0]
    Path(a.write_demo_weights).parent.mkdir(parents=True, exist_ok=True)
    np.savez(a.write_demo_weights, **{f"w{i}": rng.normal(size=(n, k)) for i, k in enumerate(ACTION_NVECS)})
    print(f"wrote {a.write_demo_weights}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
