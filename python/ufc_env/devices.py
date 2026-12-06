"""Explicit compute-device contract for Torch-based policies (imports torch only when called).

Accepted device strings: ``"cpu"``, ``"cuda"`` (the current CUDA device) and ``"cuda:N"``. There is no
``"auto"``: a request for CUDA on a machine without a usable CUDA device raises ``DeviceUnavailable``
instead of silently running on the CPU, so a benchmark never changes execution path without notice.
"""
from __future__ import annotations

import importlib.metadata
import re
from typing import Any

_DEVICE = re.compile(r'^(cpu|cuda)(?::(\d+))?$')


class DeviceUnavailable(RuntimeError):
    """The requested device does not exist on this machine (no silent CPU fallback)."""


def parse_device(spec: str) -> tuple[str, int | None]:
    if not isinstance(spec, str):
        raise ValueError('device must be a string: "cpu", "cuda" or "cuda:N"')
    match = _DEVICE.match(spec.strip().lower())
    if not match or (match.group(1) == 'cpu' and match.group(2) is not None):
        raise ValueError(f'Unsupported device {spec!r}; use "cpu", "cuda" or "cuda:N"')
    return match.group(1), None if match.group(2) is None else int(match.group(2))


def resolve_device(spec: str) -> str:
    """Validate ``spec`` and return the canonical torch device string (``cpu`` or ``cuda:N``)."""
    kind, index = parse_device(spec)
    if kind == 'cpu':
        return 'cpu'
    import torch
    if not torch.cuda.is_available():
        built = torch.version.cuda
        raise DeviceUnavailable(
            f'Device {spec!r} was requested but CUDA is not available '
            f'({"this torch build has no CUDA support" if built is None else f"torch built for CUDA {built}, no usable GPU/driver"}). '
            'Use device="cpu" explicitly; there is no automatic fallback.')
    count = torch.cuda.device_count()
    if index is None:
        index = torch.cuda.current_device()
    if not 0 <= index < count:
        raise DeviceUnavailable(f'Device {spec!r} was requested but only {count} CUDA device(s) exist')
    return f'cuda:{index}'


def _version(name: str) -> str | None:
    try:
        return importlib.metadata.version(name)
    except importlib.metadata.PackageNotFoundError:
        return None


def runtime_info(device: str | None = None) -> dict[str, Any]:
    """Versions and determinism-related settings for a run record (needs torch)."""
    import torch
    info: dict[str, Any] = {
        'torch': torch.__version__, 'stable_baselines3': _version('stable-baselines3'),
        'torch_cuda_build': torch.version.cuda, 'cuda_available': bool(torch.cuda.is_available()),
        'cudnn': torch.backends.cudnn.version() if torch.backends.cudnn.is_available() else None,
        'deterministic_algorithms': bool(torch.are_deterministic_algorithms_enabled()),
        'cudnn_deterministic': bool(torch.backends.cudnn.deterministic),
        'cudnn_benchmark': bool(torch.backends.cudnn.benchmark),
        'torch_num_threads': torch.get_num_threads(),
    }
    if device is not None:
        info['device'] = device
        if device.startswith('cuda'):
            index = int(device.split(':')[1])
            info['device_name'] = torch.cuda.get_device_name(index)
            info['device_capability'] = list(torch.cuda.get_device_capability(index))
    return info
