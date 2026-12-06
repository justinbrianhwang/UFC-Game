import importlib.util
from pathlib import Path
import pytest


def _example(name):
    path = Path(__file__).parents[2] / 'examples' / name
    if not path.is_file(): pytest.skip('examples/ are only available in a repository checkout')
    spec = importlib.util.spec_from_file_location(name.replace('.py', '') + '_example', path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    return module


@pytest.mark.train
def test_training_and_standard_runner(tmp_path):
    pytest.importorskip('stable_baselines3'); pytest.importorskip('torch')
    module = _example('train_ppo.py')
    result = module.train(out=tmp_path, timesteps=64, rollout_steps=32, max_steps=32, evaluation_seeds=(20001,), device='cpu')
    assert result['actual_timesteps'] == 64 and result['reload_verified']
    assert result['evaluation_matches'] == 2 and result['evaluation_status'] == 'complete'
    assert set(result['episode_seeds']).isdisjoint(result['evaluation_seeds'])
    assert result['device'] == 'cpu' and result['reload_device'] == 'cpu'
    assert result['runtime']['torch'] and result['runtime']['device'] == 'cpu'


@pytest.mark.train
@pytest.mark.parametrize('vec', ['dummy', 'subproc'])
def test_vectorized_ppo_example(tmp_path, vec):
    pytest.importorskip('stable_baselines3'); pytest.importorskip('torch')
    module = _example('train_ppo_parallel.py')
    r = module.train(out=tmp_path, envs=2, timesteps=256, n_steps=64, max_steps=60, vec=vec, device='cpu',
                     evaluation_seeds=(20002,))
    assert r['actual_timesteps'] >= 256 and r['n_envs'] == 2 and r['reload_verified']
    assert r['evaluation_status'] == 'complete' and r['evaluation_matches'] == 2
    first = [seeds[0] for seeds in r['episode_seeds_per_env']]
    assert first == [0, 1]                                         # env i starts at seed*1000 + i
    assert len(set(r['episode_seeds_per_env'][0]) & set(r['episode_seeds_per_env'][1])) == 0
    assert r['training_categories'].get('truncated', 0) >= 2       # short budget: truncations are counted


@pytest.mark.train
def test_stochastic_policy_rng_is_private_and_cuda_requests_fail(tmp_path):
    torch = pytest.importorskip('torch'); pytest.importorskip('stable_baselines3')
    from ufc_env.agents import SB3PolicyAgent
    from ufc_env.core import MatchSession
    from ufc_env.devices import DeviceUnavailable
    module = _example('train_ppo.py')
    module.train(out=tmp_path, timesteps=64, rollout_steps=32, max_steps=32, evaluation_seeds=(20001,), device='cpu')
    agent = SB3PolicyAgent(str(tmp_path / 'model.zip'), deterministic=False, device='cpu')
    obs = MatchSession(0, 1).reset(20001)[0]
    def actions(seed):
        agent.reset(seed, {}); return [tuple(agent.act(obs)) for _ in range(20)]
    torch.manual_seed(123); before = torch.get_rng_state()
    a, b = actions(7), actions(7)
    assert a == b and actions(8) != a                              # its own seeded stream
    assert torch.equal(torch.get_rng_state(), before)              # caller's global RNG untouched
    if not torch.cuda.is_available():
        with pytest.raises(DeviceUnavailable):
            SB3PolicyAgent(str(tmp_path / 'model.zip'), device='cuda')
