"""Run one observation-only custom policy against native reference AI and save a replay."""
from pathlib import Path
import json
from custom_agent import JabAgent
from ufc_env import _core
from ufc_env.agents import NativeAIAgent
from ufc_env.core import MatchSession

session = MatchSession(0, 1, agents=(JabAgent(), NativeAIAgent('Normal', adaptive=True)))
observations = session.reset(seed=0)
path = Path('runs/first_match.ufctrace')
path.parent.mkdir(parents=True, exist_ok=True)
session.native.start_recording('first match', json.dumps({'seeds': session.seeds}))
while session.category == 'running':
    transition = session.step()
session.native.save_trace(str(path))
print(json.dumps({'category': session.category, 'steps': session.steps, 'result': session.native.result(),
                  'replay': _core.replay_and_verify(str(path))}))
session.close()
