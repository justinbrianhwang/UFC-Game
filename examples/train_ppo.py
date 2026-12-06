"""Train an SB3 PPO MLP, reload frozen weights, then use the standard evaluation runner.

Seed ranges: training 0..9999, validation 10000..19999, held-out test 20000..29999.
The example evaluates on test seeds only; do not tune on these results.
"""
from __future__ import annotations
import argparse
from collections import Counter
import json
from pathlib import Path
import time
from typing import Any
import gymnasium as gym
import numpy as np
from ufc_env import _core
from ufc_env.agents import load_agent, SB3PolicyAgent
from ufc_env.core import MatchSession
from ufc_env.evaluation import run_evaluation, _write_json
from ufc_env.gym_env import UFCGymEnv
from ufc_env.rewards import RewardConfig
from ufc_env.schema import SDK_VERSION, OBSERVATION_SCHEMA_VERSION, ACTION_SCHEMA_VERSION

class TrainingSeeds(gym.Wrapper):
    """Explicit fresh episode seeds within the training partition; no OS entropy."""
    def __init__(self, env: gym.Env, start: int):
        super().__init__(env)
        self.next_seed=start; self.used_seeds=[]; self.completed=[]

    def reset(self, *, seed=None, options=None):
        if self.next_seed>=10000: raise RuntimeError('Training seed partition exhausted')
        effective=self.next_seed; self.next_seed+=1; self.used_seeds.append(effective)
        return self.env.reset(seed=effective,options=options)

    def step(self, action):
        obs,reward,terminated,truncated,info=self.env.step(action)
        if terminated or truncated:
            self.completed.append({'category':info['category'],'winner':info['result']['winner'],
                                   'steps':info['steps'],'seed':info['seeds']['root']})
        return obs,reward,terminated,truncated,info


def train(*, out: str | Path, timesteps: int = 100000, seed: int = 0, fighter_a: int = 0,
          fighter_b: int = 1, side: int = 0, opponent: dict | None = None,
          reward_config: RewardConfig | None = None, evaluation_seeds: tuple[int,...] = (20000,20001),
          rollout_steps: int = 500, max_steps: int = 14000, device: str = 'cpu') -> dict[str,Any]:
    import torch
    from stable_baselines3 import PPO
    from ufc_env.devices import resolve_device, runtime_info
    device=resolve_device(device)          # 'cpu' | 'cuda' | 'cuda:N'; unavailable CUDA is an error
    if not 0<=seed<10000: raise ValueError('Training seed must be in 0..9999')
    if not evaluation_seeds or any(not 20000<=s<30000 for s in evaluation_seeds):
        raise ValueError('Held-out test seeds must be in 20000..29999')
    if timesteps<=0 or rollout_steps<2: raise ValueError('Positive timesteps and rollout_steps >= 2 required')
    out=Path(out).resolve();out.mkdir(parents=True,exist_ok=True)
    if (out/'model.zip').exists(): raise FileExistsError('Use a fresh training output directory')
    torch.set_num_threads(1)
    opponent=opponent or {'class':'ufc_env.agents:NativeAIAgent','kwargs':{'difficulty':'Easy'}}
    reward_config=reward_config or RewardConfig()
    env=TrainingSeeds(UFCGymEnv(fighter_a,fighter_b,side=side,opponent=load_agent(opponent),
                               max_steps=max_steps,reward_config=reward_config),seed)
    model=PPO('MlpPolicy',env,n_steps=rollout_steps,batch_size=min(100,rollout_steps),n_epochs=4,
              learning_rate=3e-4,seed=seed,device=device,verbose=0)
    if str(model.device)!=device: raise RuntimeError(f'PPO placed on {model.device}, requested {device}')
    start=time.perf_counter()
    try: model.learn(total_timesteps=timesteps)
    finally: elapsed=time.perf_counter()-start
    model_path=out/'model.zip';model.save(model_path)
    manifest={'sdk_version':SDK_VERSION,'engine_version':_core.ENGINE_VERSION,'build_id':_core.build_id(),
              'observation_schema_version':OBSERVATION_SCHEMA_VERSION,'action_schema_version':ACTION_SCHEMA_VERSION,
              'reward_config':reward_config.to_dict(),'algorithm':'PPO','policy':'MlpPolicy','device':str(model.device),
              'runtime':runtime_info(str(model.device)),
              'requested_timesteps':timesteps,'actual_timesteps':model.num_timesteps,'training_wall_seconds':elapsed,
              'training_seed':seed,'episode_seeds':env.used_seeds,'training_completed_episodes':env.completed,
              'training_categories':dict(Counter(e['category'] for e in env.completed)),
              'seed_partitions':{'train':[0,9999],'validation':[10000,19999],'test':[20000,29999]},
              'evaluation_seeds':list(evaluation_seeds),'opponent':opponent,'fighters':[fighter_a,fighter_b],'side':side,
              'hyperparameters':{'n_steps':rollout_steps,'batch_size':min(100,rollout_steps),'n_epochs':4,'learning_rate':3e-4}}
    _write_json(model_path.with_suffix('.manifest.json'),manifest)
    reloaded=SB3PolicyAgent(str(model_path),device=device)
    probe=MatchSession(fighter_a,fighter_b);observation=probe.reset(evaluation_seeds[0])[side]
    reloaded.reset(evaluation_seeds[0],{})
    original,_=model.predict(observation.vector,deterministic=True)
    if not np.array_equal(original,reloaded.act(observation)): raise RuntimeError('Reload prediction mismatch')
    reloaded.close();env.close()
    # Agent A keeps the learner's fighter identity when changing physical sides.
    assigned=(fighter_a,fighter_b) if side==0 else (fighter_b,fighter_a)
    config={'agents':{'ppo':{'class':'ufc_env.agents:SB3PolicyAgent','checkpoint':str(model_path),'kwargs':{'device':device}},
                      'opponent':opponent},
            'matchups':[{'agent_a':'ppo','agent_b':'opponent','fighters_a':[assigned[0]],'fighters_b':[assigned[1]]}],
            'seeds':list(evaluation_seeds),'side_swap':True,'rounds':3,'max_steps':max_steps,
            'record_traces':['m000000'],'reward':reward_config.to_dict()}
    evaluation=run_evaluation(config,out/'evaluation')
    manifest['evaluation_status']=evaluation['status'];manifest['evaluation_matches']=evaluation['completed_matches']
    manifest['reload_verified']=True; manifest['reload_device']=reloaded.device
    _write_json(out/'training_report.json',manifest)
    return manifest


def _object(value: str) -> dict:
    return json.loads(Path(value[1:]).read_text(encoding='utf-8') if value.startswith('@') else value)


def main(argv=None) -> int:
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--timesteps',type=int,default=100000);p.add_argument('--seed',type=int,default=0)
    p.add_argument('--fighter-a',type=int,default=0);p.add_argument('--fighter-b',type=int,default=1)
    p.add_argument('--side',type=int,choices=(0,1),default=0);p.add_argument('--out',default='runs/ppo_easy_100k')
    p.add_argument('--opponent',type=_object);p.add_argument('--reward-config',type=_object,default={})
    p.add_argument('--eval-seeds',default='20000,20001');p.add_argument('--max-steps',type=int,default=14000)
    p.add_argument('--rollout-steps',type=int,default=500)
    p.add_argument('--device',default='cpu',help='cpu (default), cuda or cuda:N; CUDA must be available, no fallback')
    a=p.parse_args(argv)
    result=train(out=a.out,timesteps=a.timesteps,seed=a.seed,fighter_a=a.fighter_a,fighter_b=a.fighter_b,side=a.side,
                 opponent=a.opponent,reward_config=RewardConfig(**a.reward_config),
                 evaluation_seeds=tuple(map(int,a.eval_seeds.split(','))),max_steps=a.max_steps,rollout_steps=a.rollout_steps,device=a.device)
    print(json.dumps({k:result[k] for k in ('actual_timesteps','training_wall_seconds','training_categories','evaluation_matches','evaluation_status','device')}))
    return 0 if result['evaluation_status']=='complete' else 1

if __name__=='__main__': raise SystemExit(main())
