import importlib.util
from pathlib import Path
import pytest

@pytest.mark.train
def test_training_and_standard_runner(tmp_path):
    pytest.importorskip('stable_baselines3');pytest.importorskip('torch')
    path=Path(__file__).parents[2]/'examples/train_ppo.py'
    spec=importlib.util.spec_from_file_location('train_ppo_example',path)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    result=module.train(out=tmp_path,timesteps=64,rollout_steps=32,max_steps=32,evaluation_seeds=(20001,))
    assert result['actual_timesteps']==64 and result['reload_verified']
    assert result['evaluation_matches']==2 and result['evaluation_status']=='complete'
    assert set(result['episode_seeds']).isdisjoint(result['evaluation_seeds'])
