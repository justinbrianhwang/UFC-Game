"""Minimal observation-only custom agent; no native or privileged state access."""
import numpy as np

class JabAgent:
    privileged = False
    carries_state_across_matches = False

    def reset(self, seed, metadata):
        self.rng = np.random.default_rng(seed)
        self.cooldown = 0

    def act(self, observation):
        state = observation.to_dict()
        if not state['round_phase.fighting']:
            return {}
        self.cooldown -= 1
        strike = self.cooldown <= 0
        if strike:
            self.cooldown = int(self.rng.integers(18, 23))
        return {'moveDir': int(state['self.signed_distance'] * 1420 > 130),
                'hasAttack': strike, 'attack': 0}

    def close(self):
        pass
