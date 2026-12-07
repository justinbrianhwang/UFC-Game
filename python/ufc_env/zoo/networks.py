"""Network building blocks for the model zoo (needs PyTorch and Stable-Baselines3).

- ``HistoryTransformerExtractor``: temporal Transformer over the last W observations supplied by
  ``HistoryWrapper`` (explicit stacked history, oldest first, with a validity column). Causal attention mask;
  steps before the episode start are zero inputs marked with a learned padding embedding (not masked out:
  with a causal mask, fully masked early rows would produce NaN). The output is the encoding of the newest
  step, so only past and current observations are used. Learned positional embeddings.
- ``ViTExtractor``: a small Vision Transformer (patch embedding, CLS token, learned positions, pre-norm
  encoder layers) trained from random initialisation; no pretrained weights are downloaded.
- ``BCNetwork``: MLP with one categorical head per action dimension (behaviour cloning).
"""
from __future__ import annotations

import gymnasium as gym
import numpy as np
import torch
from torch import nn
from stable_baselines3.common.torch_layers import BaseFeaturesExtractor


class HistoryTransformerExtractor(BaseFeaturesExtractor):
    def __init__(self, observation_space: gym.spaces.Box, d_model: int = 64, heads: int = 4, layers: int = 2,
                 features_dim: int = 128):
        window, width = observation_space.shape          # (W, F + 1); last column = 1 for real steps
        super().__init__(observation_space, features_dim)
        self.window, self.features = window, width - 1
        self.embed = nn.Linear(self.features, d_model)
        self.position = nn.Parameter(torch.zeros(1, window, d_model))
        self.pad = nn.Parameter(torch.zeros(1, 1, d_model))
        nn.init.normal_(self.position, std=0.02); nn.init.normal_(self.pad, std=0.02)
        layer = nn.TransformerEncoderLayer(d_model, heads, dim_feedforward=2 * d_model, dropout=0.0, batch_first=True,
                                           norm_first=True)
        self.encoder = nn.TransformerEncoder(layer, layers, enable_nested_tensor=False)
        self.head = nn.Sequential(nn.LayerNorm(d_model), nn.Linear(d_model, features_dim), nn.ReLU())
        causal = torch.triu(torch.ones(window, window, dtype=torch.bool), diagonal=1)
        self.register_buffer("causal", causal, persistent=False)

    def forward(self, obs: torch.Tensor) -> torch.Tensor:
        x, valid = obs[..., :-1], obs[..., -1:]
        h = self.embed(x) * valid + self.pad * (1 - valid) + self.position
        h = self.encoder(h, mask=self.causal)
        return self.head(h[:, -1])                                # newest step attends only to the past


class ViTExtractor(BaseFeaturesExtractor):
    def __init__(self, observation_space: gym.spaces.Box, patch: int = 12, d_model: int = 64, heads: int = 4,
                 layers: int = 2, features_dim: int = 128):
        c, h, w = observation_space.shape                       # SB3 transposes HWC images to CHW
        if h % patch or w % patch: raise ValueError(f"image {h}x{w} is not divisible by patch size {patch}")
        super().__init__(observation_space, features_dim)
        self.patches = (h // patch) * (w // patch)
        self.embed = nn.Conv2d(c, d_model, kernel_size=patch, stride=patch)
        self.cls = nn.Parameter(torch.zeros(1, 1, d_model))
        self.position = nn.Parameter(torch.zeros(1, self.patches + 1, d_model))
        nn.init.normal_(self.position, std=0.02); nn.init.normal_(self.cls, std=0.02)
        layer = nn.TransformerEncoderLayer(d_model, heads, dim_feedforward=2 * d_model, dropout=0.0, batch_first=True,
                                           norm_first=True)
        self.encoder = nn.TransformerEncoder(layer, layers, enable_nested_tensor=False)
        self.head = nn.Sequential(nn.LayerNorm(d_model), nn.Linear(d_model, features_dim), nn.ReLU())

    def forward(self, obs: torch.Tensor) -> torch.Tensor:
        x = self.embed(obs).flatten(2).transpose(1, 2)            # (B, patches, d)  - SB3 already scaled to [0, 1]
        x = torch.cat([self.cls.expand(x.shape[0], -1, -1), x], dim=1) + self.position
        return self.head(self.encoder(x)[:, 0])


class BCNetwork(nn.Module):
    def __init__(self, obs_dim: int, nvec: tuple[int, ...], hidden: int = 256):
        super().__init__()
        self.nvec = tuple(int(n) for n in nvec)
        self.body = nn.Sequential(nn.Linear(obs_dim, hidden), nn.ReLU(), nn.Linear(hidden, hidden), nn.ReLU())
        self.heads = nn.ModuleList([nn.Linear(hidden, n) for n in self.nvec])

    def forward(self, obs: torch.Tensor) -> list[torch.Tensor]:
        z = self.body(obs)
        return [head(z) for head in self.heads]

    @torch.no_grad()
    def predict(self, obs: np.ndarray) -> np.ndarray:
        logits = self.forward(torch.as_tensor(obs, dtype=torch.float32).reshape(1, -1))
        return np.array([int(l.argmax(dim=1)[0]) for l in logits], dtype=np.int64)


def count_parameters(module: nn.Module) -> dict[str, int]:
    total = sum(p.numel() for p in module.parameters())
    trainable = sum(p.numel() for p in module.parameters() if p.requires_grad)
    return {"total": int(total), "trainable": int(trainable)}
