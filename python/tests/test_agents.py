import json
import numpy as np
import pytest
from ufc_env import _core
from ufc_env.agents import NativeAIAgent, NoopAgent, ScriptedAgent, SB3PolicyAgent, load_agent
from ufc_env.core import MatchSession, AgentFailure
from ufc_env.rewards import RewardConfig

@pytest.mark.parametrize('adaptive', [False, True])
def test_native_agent_reset(adaptive):
    s=MatchSession(agents=(NativeAIAgent('Hard', adaptive), ScriptedAgent()))
    def run():
        s.reset(7)
        hashes=[]
        for _ in range(500):
            s.step(); hashes.append(_core.hash_observation(s.raw))
        return hashes
    assert run() == run()
    s.close()


def test_loader_and_policy_failure():
    assert isinstance(load_agent({'class':'ufc_env.agents:NoopAgent'}), NoopAgent)
    class Broken(NoopAgent):
        def act(self, observation): raise RuntimeError('intentional test failure')
    s=MatchSession(agents=(Broken(),NoopAgent()));s.reset(0)
    with pytest.raises(AgentFailure, match='intentional'): s.step()
    assert s.category == 'failed' and s.steps == 0


@pytest.mark.train
def test_sb3_save_reload(tmp_path):
    sb3=pytest.importorskip('stable_baselines3'); torch=pytest.importorskip('torch')
    torch.set_num_threads(1)
    from ufc_env.gym_env import UFCGymEnv
    env=UFCGymEnv(max_steps=64, opponent=ScriptedAgent())
    model=sb3.PPO('MlpPolicy',env,n_steps=32,batch_size=32,n_epochs=1,seed=31,device='cpu',verbose=0)
    model.learn(64)
    path=tmp_path/'model.zip';model.save(path)
    manifest={'observation_schema_version':1,'action_schema_version':1,'reward_config':RewardConfig().to_dict()}
    path.with_suffix('.manifest.json').write_text(json.dumps(manifest),encoding='utf-8')
    agent=SB3PolicyAgent(str(path))
    s=MatchSession(agents=(agent,NoopAgent()),max_steps=8); obs=s.reset(1001)
    expected,_=model.predict(obs[0].vector,deterministic=True)
    assert np.array_equal(expected, agent.act(obs[0]))
    while s.category=='running': s.step()
    assert s.category=='truncated'
    s.reset(1001); assert agent.state is None and agent.episode_start[0]
    assert all(not p.requires_grad for p in agent.model.policy.parameters())
    manifest['action_schema_version']=999
    path.with_suffix('.manifest.json').write_text(json.dumps(manifest),encoding='utf-8')
    with pytest.raises(ValueError,match='schema'): SB3PolicyAgent(str(path))
    env.close(); s.close()
