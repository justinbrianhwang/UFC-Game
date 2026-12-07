"""Behaviour cloning: demonstrations from real simulated matches, split by whole trajectories.

Teacher: the built-in native AI (privileged: it reads the engine). Student: a policy on the public numeric
observation of the same side. The dataset records the teacher's access separately from the student's.
Offline action-prediction accuracy is reported, but it does not establish combat performance; the closed-loop
evaluation in the training report does that (and only for the bounded smoke matches).
"""
from __future__ import annotations

import json
from pathlib import Path

import numpy as np

from ..agents import NativeAIAgent, load_agent
from ..core import MatchSession
from ..schema import ACTION_NVECS, ACTION_NVECS_V2, schema_for_ruleset


def command_to_vector(cmd, schema: int) -> np.ndarray:
    """Ego-centric FighterCommand (as returned by NativeAIAgent.act) -> MultiDiscrete action vector."""
    move = 2 if cmd.moveDir > 0.5 else 0 if cmd.moveDir < -0.5 else 1
    if cmd.special: strike = 11
    elif cmd.hasAttack or (schema == 2 and cmd.feint): strike = int(cmd.attack) + 1
    else: strike = 0
    dodge = 1 if cmd.slip else 2 if cmd.duck else 0
    v = [move, int(cmd.guard), int(cmd.fastStep), strike, dodge]
    if schema == 2: v += [int(cmd.grapple), int(cmd.switchStance), int(cmd.feint)]
    return np.asarray(v, dtype=np.int64)


def collect(spec, out: Path) -> dict:
    schema = schema_for_ruleset(spec.ruleset)
    rng = np.random.default_rng([spec.seed, 0xBC])
    obs_rows, act_rows, traj, steps = [], [], [], []
    episodes = []
    for e in range(spec.bc_episodes):
        seed = int(rng.integers(0, 10000))                         # training partition
        teacher, opponent = NativeAIAgent("Hard"), load_agent(dict(spec.opponent))
        agents = [None, None]; agents[spec.side] = teacher; agents[1 - spec.side] = opponent
        s = MatchSession(spec.fighter_a, spec.fighter_b, agents=tuple(agents), ruleset=spec.ruleset, max_steps=spec.max_steps)
        s.reset(seed)
        n = 0
        while s.category == "running":
            obs = s.observations()
            a_teacher = teacher.act(obs[spec.side]); a_opp = opponent.act(obs[1 - spec.side])
            obs_rows.append(np.asarray(obs[spec.side].vector, dtype=np.float32))
            act_rows.append(command_to_vector(a_teacher, schema)); traj.append(e); steps.append(n)
            pair = [None, None]; pair[spec.side] = a_teacher; pair[1 - spec.side] = a_opp
            s.step(tuple(pair)); n += 1
        episodes.append({"trajectory": e, "seed": seed, "steps": n, "category": s.category})
        s.close()
    data = {"obs": np.stack(obs_rows), "actions": np.stack(act_rows), "trajectory": np.asarray(traj), "step": np.asarray(steps)}
    np.savez_compressed(out / "demonstrations.npz", **data)
    meta = {"teacher": {"class": "ufc_env.agents:NativeAIAgent", "difficulty": "Hard", "information_access": "privileged"},
            "student_information_access": "public_observation", "ruleset": spec.ruleset, "observation_schema": schema,
            "observation_mode": "state", "action_schema": schema, "opponent": spec.opponent,
            "fighters": [spec.fighter_a, spec.fighter_b], "side": spec.side, "control_dt": 1 / 60,
            "episodes": episodes, "frames": int(len(obs_rows)), "images_stored": False}
    (out / "demonstrations.json").write_text(json.dumps(meta, indent=1), encoding="utf-8")
    return {"data": data, "meta": meta}


def split_by_trajectory(trajectory: np.ndarray, seed: int, fractions=(0.5, 0.25, 0.25)) -> dict[str, np.ndarray]:
    ids = np.unique(trajectory)
    np.random.default_rng([seed, 0x5917]).shuffle(ids)
    n = len(ids)
    n_train = max(1, int(round(n * fractions[0]))); n_val = max(1, int(round(n * fractions[1]))) if n >= 3 else 0
    parts = {"train": ids[:n_train], "validation": ids[n_train:n_train + n_val], "test": ids[n_train + n_val:]}
    return {k: np.isin(trajectory, v) for k, v in parts.items()} | {"trajectories": {k: v.tolist() for k, v in parts.items()}}


def train_bc(spec, out: Path) -> dict:
    import torch
    from .networks import BCNetwork, count_parameters
    collected = collect(spec, out)
    d = collected["data"]
    schema = schema_for_ruleset(spec.ruleset)
    nvec = ACTION_NVECS_V2 if schema == 2 else ACTION_NVECS
    split = split_by_trajectory(d["trajectory"], spec.seed)
    net = BCNetwork(d["obs"].shape[1], nvec)
    before = torch.nn.utils.parameters_to_vector(net.parameters()).detach().clone()
    opt = torch.optim.Adam(net.parameters(), lr=1e-3)
    X = torch.as_tensor(d["obs"]); Y = torch.as_tensor(d["actions"])
    train_idx = np.flatnonzero(split["train"])
    gen = torch.Generator().manual_seed(spec.seed)
    losses = []
    updates = 0
    for epoch in range(spec.bc_epochs):
        order = torch.as_tensor(train_idx)[torch.randperm(len(train_idx), generator=gen)]
        total = 0.0
        for i in range(0, len(order), 256):
            b = order[i:i + 256]
            logits = net(X[b])
            loss = sum(torch.nn.functional.cross_entropy(l, Y[b, k]) for k, l in enumerate(logits))
            opt.zero_grad(); loss.backward(); opt.step(); updates += 1
            total += float(loss.detach()) * len(b)
        losses.append(total / max(1, len(train_idx)))
    after = torch.nn.utils.parameters_to_vector(net.parameters()).detach()

    def metrics(mask):
        idx = np.flatnonzero(mask)
        if len(idx) == 0: return None
        with torch.no_grad():
            pred = torch.stack([l.argmax(dim=1) for l in net(X[idx])], dim=1).numpy()
        truth = d["actions"][idx]
        majority = [float(np.mean(truth[:, k] == np.bincount(d["actions"][split["train"], k]).argmax())) for k in range(len(nvec))]
        return {"frames": int(len(idx)), "per_dimension_accuracy": [float(np.mean(pred[:, k] == truth[:, k])) for k in range(len(nvec))],
                "exact_match": float(np.mean(np.all(pred == truth, axis=1))), "majority_class_accuracy": majority}
    torch.save({"state_dict": net.state_dict(), "obs_dim": int(d["obs"].shape[1]), "nvec": list(nvec), "hidden": 256}, out / "model.pt")
    reloaded = BCNetwork(int(d["obs"].shape[1]), nvec); reloaded.load_state_dict(torch.load(out / "model.pt", weights_only=True)["state_dict"])
    probe = d["obs"][:32]
    same = all(np.array_equal(net.predict(o), reloaded.predict(o)) for o in probe)
    return {"actual_timesteps": None, "training_frames": int(len(train_idx)), "optimizer_updates": updates, "epochs": spec.bc_epochs,
            "parameter_change_l2": float(torch.linalg.vector_norm(after - before)), "losses": losses,
            "reload_predictions_equal": bool(same), "parameters": count_parameters(net),
            "architecture": f"MLP {d['obs'].shape[1]}-256-256 with {len(nvec)} categorical heads",
            "dataset": {**collected["meta"], "split": split["trajectories"], "split_rule": "whole trajectories (seeded shuffle)"},
            "offline_metrics": {k: metrics(split[k]) for k in ("train", "validation", "test")},
            "note": "offline accuracy does not establish combat performance; see evaluation"}
