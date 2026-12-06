"""Agents that fail on purpose, for worker-failure and interruption tests."""
import os

from ufc_env.agents import NoopAgent


class ProcessKillerAgent(NoopAgent):
    """Terminates its worker process (like a native crash) in matches whose root seed is ``target``."""

    def __init__(self, target: int = 13):
        self.target = target

    def reset(self, seed, metadata):
        self.crash = metadata.get("seeds", {}).get("root") == self.target

    def act(self, observation):
        if self.crash:
            os._exit(3)
        return {}


class InterruptingAgent(NoopAgent):
    """Raises KeyboardInterrupt (as Ctrl+C would) in the match whose root seed is ``target``."""

    def __init__(self, target: int = 13):
        self.target = target

    def reset(self, seed, metadata):
        if metadata.get("seeds", {}).get("root") == self.target:
            raise KeyboardInterrupt
