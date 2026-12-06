"""Device selection, checkpoint portability and per-agent Torch RNG isolation.

CUDA tests perform real training/inference only when a CUDA device is available. A skip is not
GPU validation. The small training budgets exercise integration, not policy strength.
"""
import importlib.util
import json
from pathlib import Path

import numpy as np
import pytest

from ufc_env.agents import SB3PolicyAgent, resolve_torch_device
from ufc_env.core import MatchSession

pytestmark = pytest.mark.train

# SB3 emits this performance advisory for every GPU MlpPolicy construction/reload. Keep it
# visible in CUDA tests even under -W error; every other warning still follows the strict policy.
_SB3_GPU_MLP_ADVISORY = (
    r'default:^You are trying to run PPO on the GPU, but it is primarily intended to run on the CPU '
    r'when not using a CNN policy \(you are using ActorCriticPolicy which should be a MlpPolicy\)\.'
    r':UserWarning:^stable_baselines3\.common\.on_policy_algorithm$'
)


@pytest.fixture(scope='module')
def torch():
    module = pytest.importorskip('torch')
    pytest.importorskip('stable_baselines3')
    return module


@pytest.fixture(scope='module')
def training_example(torch):
    path = Path(__file__).parents[2] / 'examples' / 'train_ppo.py'
    if not path.is_file():
        pytest.skip('The training example is required; run this test from the source checkout')
    spec = importlib.util.spec_from_file_location('train_ppo_devices', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope='module')
def cpu_checkpoint(training_example, tmp_path_factory):
    out = tmp_path_factory.mktemp('cpu_device_training')
    report = training_example.train(out=out, timesteps=64, rollout_steps=32, max_steps=32,
                                    seed=37, evaluation_seeds=(20031,), deterministic_torch=True)
    return out / 'model.zip', report


@pytest.mark.parametrize('device', ['auto', 'mps', 'cpu:1', 'cuda:-1'])
def test_only_explicit_supported_devices_are_accepted(torch, device):
    with pytest.raises(ValueError, match='explicit device'):
        resolve_torch_device(device)


def test_unavailable_cuda_fails_before_creating_training_results(torch, training_example, monkeypatch, tmp_path):
    monkeypatch.setattr(torch.cuda, 'is_available', lambda: False)
    with pytest.raises(RuntimeError, match='cannot access a CUDA GPU'):
        resolve_torch_device('cuda')
    with pytest.raises(RuntimeError, match='cannot access a CUDA GPU'):
        SB3PolicyAgent(str(tmp_path / 'missing.zip'), device='cuda:0')
    out = tmp_path / 'unavailable_cuda'
    with pytest.raises(RuntimeError, match='cannot access a CUDA GPU'):
        training_example.train(out=out, timesteps=64, rollout_steps=32, device='cuda')
    assert not out.exists()


def test_unavailable_cuda_index_is_rejected(torch, monkeypatch):
    monkeypatch.setattr(torch.cuda, 'is_available', lambda: True)
    monkeypatch.setattr(torch.cuda, 'device_count', lambda: 1)
    with pytest.raises(ValueError, match='index 9 is unavailable'):
        resolve_torch_device('cuda:9')


def test_cpu_training_records_device_and_uses_frozen_evaluation(torch, cpu_checkpoint):
    checkpoint, report = cpu_checkpoint
    assert report['device'] == 'cpu'
    assert report['runtime']['requested_device'] == report['runtime']['resolved_device'] == 'cpu'
    assert report['runtime']['deterministic_torch_requested']
    assert report['runtime']['deterministic_algorithms'] and not report['runtime']['deterministic_warn_only']
    assert report['runtime']['torch_version'] == str(torch.__version__)
    assert report['runtime']['evaluation_deterministic']
    assert report['actual_timesteps'] == 64 and report['reload_verified']
    assert report['evaluation_status'] == 'complete' and report['evaluation_matches'] == 2
    stored = json.loads(checkpoint.with_suffix('.manifest.json').read_text(encoding='utf-8'))
    assert stored['runtime'] == report['runtime']
    evaluation = json.loads((checkpoint.parent / 'evaluation' / 'manifest.json').read_text(encoding='utf-8'))
    assert evaluation['config']['agents']['ppo']['kwargs'] == {'device': 'cpu', 'deterministic': True}
    agent = SB3PolicyAgent(str(checkpoint), device='cpu')
    assert agent.model.device.type == 'cpu'
    assert all(not parameter.requires_grad for parameter in agent.model.policy.parameters())
    agent.close()


def test_training_settings_are_restored_after_failure(torch, training_example, monkeypatch, tmp_path):
    from stable_baselines3 import PPO
    def settings():
        return (torch.get_num_threads(), torch.are_deterministic_algorithms_enabled(),
                torch.is_deterministic_algorithms_warn_only_enabled(),
                torch.backends.cudnn.benchmark, torch.backends.cudnn.deterministic)
    before = settings()
    def fail(*args, **kwargs):
        assert torch.are_deterministic_algorithms_enabled()
        raise RuntimeError('intentional optimizer failure')
    monkeypatch.setattr(PPO, 'learn', fail)
    with pytest.raises(RuntimeError, match='intentional optimizer failure'):
        training_example.train(out=tmp_path / 'failure', timesteps=64, rollout_steps=32,
                               deterministic_torch=True)
    assert settings() == before
    assert not (tmp_path / 'failure' / 'model.zip').exists()


def _check_rng_isolation(torch, checkpoint, device):
    first = SB3PolicyAgent(str(checkpoint), device=device, deterministic=False)
    other = SB3PolicyAgent(str(checkpoint), device=device, deterministic=False)
    session = MatchSession()
    observation = session.reset(1234)[0]
    cuda_device = first.device if first.device.type == 'cuda' else None
    cpu_before = torch.get_rng_state().clone()
    cuda_before = torch.cuda.get_rng_state(cuda_device).clone() if cuda_device is not None else None
    try:
        first.reset(123, {})
        expected = np.stack([first.act(observation) for _ in range(16)])
        first.reset(123, {})
        other.reset(789, {})
        interleaved = []
        for _ in range(16):
            other.act(observation)
            interleaved.append(first.act(observation))
        assert np.array_equal(expected, np.stack(interleaved))
        assert torch.equal(cpu_before, torch.get_rng_state())
        if cuda_device is not None:
            assert torch.equal(cuda_before, torch.cuda.get_rng_state(cuda_device))
    finally:
        first.close(); other.close(); session.close()


def test_cpu_stochastic_agents_preserve_global_rng_and_private_sequences(torch, cpu_checkpoint):
    _check_rng_isolation(torch, cpu_checkpoint[0], 'cpu')


def test_failed_stochastic_prediction_restores_global_rng(torch, cpu_checkpoint, monkeypatch):
    agent = SB3PolicyAgent(str(cpu_checkpoint[0]), deterministic=False)
    session = MatchSession()
    observation = session.reset(11)[0]
    agent.reset(22, {})
    before = torch.get_rng_state().clone()
    def fail(*args, **kwargs):
        torch.rand(8)
        raise RuntimeError('intentional prediction failure')
    monkeypatch.setattr(agent.model, 'predict', fail)
    try:
        with pytest.raises(RuntimeError, match='intentional prediction failure'):
            agent.act(observation)
        assert torch.equal(before, torch.get_rng_state())
    finally:
        agent.close(); session.close()


@pytest.mark.filterwarnings(_SB3_GPU_MLP_ADVISORY)
def test_cuda_training_checkpoint_reload_and_evaluation(torch, training_example, tmp_path):
    if not torch.cuda.is_available():
        pytest.skip('CUDA hardware is unavailable; no GPU training was executed')
    device = f'cuda:{torch.cuda.device_count() - 1}'
    report = training_example.train(out=tmp_path, timesteps=64, rollout_steps=32, max_steps=32,
                                    seed=37, evaluation_seeds=(20031,), device=device)
    assert report['device'] == report['runtime']['resolved_device'] == device
    assert report['runtime']['device_name'] == torch.cuda.get_device_name(torch.device(device))
    assert report['actual_timesteps'] == 64 and report['reload_verified']
    assert report['evaluation_status'] == 'complete' and report['evaluation_matches'] == 2
    gpu_agent = SB3PolicyAgent(str(tmp_path / 'model.zip'), device=device)
    cpu_agent = SB3PolicyAgent(str(tmp_path / 'model.zip'), device='cpu')
    try:
        assert all(p.device == torch.device(device) for p in gpu_agent.model.policy.parameters())
        for gpu, cpu in zip(gpu_agent.model.policy.parameters(), cpu_agent.model.policy.parameters(), strict=True):
            assert torch.equal(gpu.detach().cpu(), cpu.detach())
    finally:
        gpu_agent.close(); cpu_agent.close()


@pytest.mark.filterwarnings(_SB3_GPU_MLP_ADVISORY)
def test_cuda_stochastic_agents_preserve_global_rng_and_private_sequences(torch, cpu_checkpoint):
    if not torch.cuda.is_available():
        pytest.skip('CUDA hardware is unavailable; no GPU inference was executed')
    _check_rng_isolation(torch, cpu_checkpoint[0], f'cuda:{torch.cuda.device_count() - 1}')
