"""Python client for the local live-simulation server (protocol 2, see docs/PROTOCOL.md).

The server (``ufc-server`` or the game's ``--live`` mode) owns the only authoritative simulation of
each match. This client sends schema-1 actions, receives the post-step state and encodes it with
the same observation encoder as ``MatchSession``; rewards are computed with the same ``RewardConfig``.
Floats travel as ``%.9g`` text and are rounded back to float32, so a match played through the server
produces the same observation vectors, rewards and hashes as the same match played through
``MatchSession`` with the same seeds and actions.

Lifecycle::

    with SimulationClient(port=8765) as client:
        match = client.create_match(fighter_a=0, fighter_b=1, controllers=("external", "native:Hard"))
        observations = match.reset(seed=42)
        while not match.done:
            t = match.step({"fighter_0": my_agent.act(observations["fighter_0"])})
            observations = t.observations
        print(match.result())
        match.close()

Only "external" sides take actions from clients. ``native:<Difficulty>[:adaptive]`` sides are played by
the server's built-in AI, which reads the full simulator state (a privileged reference opponent).
"""
from __future__ import annotations

from copy import deepcopy
from dataclasses import dataclass, field
import itertools
import json
import socket
import time
from typing import Any, Mapping

import numpy as np

from .actions import to_native
from .rewards import AdvancedRewardConfig, RewardConfig
from .schema import AgentObservation, encode_observation, schema_for_ruleset

PROTOCOL_VERSION = 2              # protocol 1 servers (2.3.x) are still reachable with protocol=1
DEFAULT_PORT = 8765
AGENTS = ("fighter_0", "fighter_1")
_COMMAND_FIELDS = ("moveDir", "fastStep", "guard", "slip", "duck", "hasAttack", "attack", "special")
_FIGHTER_FLOATS = ("x", "health", "stamina", "headDamage", "bodyDamage", "legDamage", "phaseProgress", "specialCooldown")
_OBS_FLOATS = ("distance", "roundTimeLeft", "fightSeconds")
_STAT_FLOATS = ("damage_dealt", "damage_taken", "calculated_damage_dealt")


class ProtocolError(RuntimeError):
    """The server rejected a request. ``code`` is the protocol error code (e.g. ``stale_step``)."""

    def __init__(self, code: str, message: str):
        super().__init__(f"{code}: {message}")
        self.code = code
        self.message = message


def _f32(value: float) -> float:
    return float(np.float32(value))


_ADV_FLOATS = ("stanceSwitchProgress", "cageDistance", "attemptProgress", "heldProgress", "recovery")


def _decode_observation(raw: dict) -> dict:
    data = dict(raw)
    data["fighters"] = []
    for fighter in raw["fighters"]:
        f = dict(fighter)
        for key in _FIGHTER_FLOATS: f[key] = _f32(f[key])
        data["fighters"].append(f)
    for key in _OBS_FLOATS: data[key] = _f32(data[key])
    if "advanced" in raw:
        adv = dict(raw["advanced"])
        for key in ("clinchControl", "submissionProgress"): adv[key] = _f32(adv[key])
        adv["fighters"] = []
        for fighter in raw["advanced"]["fighters"]:
            f = dict(fighter)
            for key in _ADV_FLOATS: f[key] = _f32(f[key])
            adv["fighters"].append(f)
        data["advanced"] = adv
    return data


def _decode_stats(stats: dict) -> dict:
    out = dict(stats)
    for key in _STAT_FLOATS: out[key] = _f32(out[key])
    return out


def _command_json(command, advanced: bool = False) -> dict:
    out = {"moveDir": float(command.moveDir), "fastStep": bool(command.fastStep), "guard": bool(command.guard),
           "slip": bool(command.slip), "duck": bool(command.duck), "hasAttack": bool(command.hasAttack),
           "attack": int(command.attack), "special": bool(command.special)}
    if advanced:
        out.update(switchStance=bool(command.switchStance), feint=bool(command.feint), grapple=int(command.grapple))
    return out


def policy_seeds_for(root: int) -> tuple[int, int]:
    """The per-side policy seeds MatchSession derives from a root seed (SeedSequence children 1 and 2)."""
    streams = np.random.SeedSequence(int(root)).spawn(3)
    return tuple(int(s.generate_state(1, dtype=np.uint64)[0]) for s in streams[1:])


@dataclass(frozen=True)
class LiveTransition:
    observations: dict[str, AgentObservation]
    rewards: dict[str, float]
    terminated: bool
    truncated: bool
    info: dict[str, Any] = field(default_factory=dict)


class SimulationClient:
    """One TCP connection to a local server. Not thread-safe; use one client per thread/process."""

    def __init__(self, host: str = "127.0.0.1", port: int = DEFAULT_PORT, *, timeout: float | None = 30.0,
                 name: str = "ufc_env.client", protocol: int = PROTOCOL_VERSION):
        """``protocol`` 2 (default) or 1 (Legacy sessions only; also what a 2.3.x server speaks)."""
        if protocol not in (1, 2): raise ValueError("protocol must be 1 or 2")
        self.protocol = protocol
        self.host, self.port, self.timeout = host, port, timeout
        self._sock = socket.create_connection((host, port), timeout=timeout)
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._buffer = b""
        self._ids = itertools.count(1)
        self.closed = False
        self.server_info = self.request("hello", protocol=protocol, client=name[:64])
        self.max_message_bytes = int(self.server_info["max_message_bytes"])

    # ------------------------------------------------------------------ transport
    def _send(self, message: dict) -> None:
        line = json.dumps(message, ensure_ascii=True, allow_nan=False, separators=(",", ":")).encode("ascii") + b"\n"
        if len(line) > getattr(self, "max_message_bytes", 65536):
            raise ValueError("request exceeds the server's message size limit")
        self._sock.sendall(line)

    def _read_line(self, timeout: float | None) -> bytes:
        deadline = None if timeout is None else time.monotonic() + timeout
        while b"\n" not in self._buffer:
            if deadline is not None:
                remaining = deadline - time.monotonic()
                if remaining <= 0: raise TimeoutError("No response from the simulation server")
                self._sock.settimeout(remaining)
            else:
                self._sock.settimeout(None)
            try:
                chunk = self._sock.recv(65536)
            except socket.timeout as exc:
                raise TimeoutError("No response from the simulation server") from exc
            if not chunk:
                self.close()
                raise ConnectionError("The simulation server closed the connection")
            self._buffer += chunk
        line, self._buffer = self._buffer.split(b"\n", 1)
        return line

    def request(self, op: str, *, timeout: float | None | str = "default", **fields) -> dict:
        """Send one request and wait for its response; raises ProtocolError for ``ok: false``."""
        if self.closed: raise ConnectionError("Client is closed")
        request_id = next(self._ids)
        self._send({"id": request_id, "op": op, **fields})
        wait = self.timeout if timeout == "default" else timeout
        while True:
            response = json.loads(self._read_line(wait))
            if response.get("id") not in (request_id, None):
                continue                                   # a late answer to an abandoned request
            if not response.get("ok"):
                error = response.get("error") or {}
                raise ProtocolError(error.get("code", "unknown"), error.get("message", ""))
            return response

    # ------------------------------------------------------------------ sessions
    def create_match(self, fighter_a: int = 0, fighter_b: int = 1, rounds: int = 3, *,
                     controllers: tuple[str, str] = ("external", "external"), names: tuple[str, str] | None = None,
                     max_steps: int = 20000, record: bool = False, claim: tuple[bool, bool] | None = None,
                     reward_config: RewardConfig | AdvancedRewardConfig | None = None,
                     ruleset: str = "legacy", render: bool = False) -> "LiveMatch":
        """``render=True`` (protocol 2) keeps a server-side renderer for ``LiveMatch.frame()``."""
        schema_for_ruleset(ruleset)
        fields = {"fighter_a": fighter_a, "fighter_b": fighter_b, "rounds": rounds, "max_steps": max_steps,
                  "controllers": list(controllers), "record": record}
        if render: fields["render"] = True
        if ruleset != "legacy": fields["ruleset"] = ruleset   # protocol-1 messages stay exactly as before
        if names is not None: fields["names"] = [str(n)[:64] for n in names]
        if claim is not None: fields["claim"] = [bool(c) for c in claim]
        r = self.request("create", **fields)
        external = [c == "external" for c in controllers]
        sides = tuple(i for i in range(2) if external[i] and (claim is None or claim[i]))
        return LiveMatch(self, r["session"], (fighter_a, fighter_b), tuple(controllers), sides, owner=True,
                         owner_token=r["owner_token"], side_tokens=tuple(r["side_tokens"]), max_steps=max_steps,
                         reward_config=reward_config, ruleset=ruleset)

    def attach(self, session: str, token: str, *, name: str | None = None,
               reward_config: RewardConfig | None = None) -> "LiveMatch":
        """Take control of a side (side token) or of a whole session (owner token) created elsewhere."""
        fields = {"session": session, "token": token}
        if name is not None: fields["name"] = name[:64]
        r = self.request("attach", **fields)
        summary = r["summary"]
        match = LiveMatch(self, session, tuple(summary["fighters"]), tuple(summary["controllers"]), tuple(r["sides"]),
                          owner=r["role"] == "owner", max_steps=summary["max_steps"], reward_config=reward_config,
                          ruleset=summary.get("ruleset", "legacy"))
        match.sync()
        return match

    def sessions(self) -> list[dict]:
        return self.request("sessions")["sessions"]

    def close(self) -> None:
        """Close the connection (also after the server dropped it); safe to call more than once."""
        self.closed = True
        try: self._sock.close()
        except OSError: pass

    def __enter__(self): return self
    def __exit__(self, *exc): self.close()


class LiveMatch:
    """A server-side session seen from this client. ``sides`` are the sides this client controls."""

    def __init__(self, client: SimulationClient, session: str, fighters, controllers, sides, *, owner: bool,
                 owner_token: str | None = None, side_tokens=(None, None), max_steps: int = 20000,
                 reward_config: RewardConfig | AdvancedRewardConfig | None = None, ruleset: str = "legacy"):
        self.client, self.id, self.fighters, self.controllers = client, session, tuple(fighters), tuple(controllers)
        self.sides, self.owner = tuple(sides), owner
        self.owner_token, self.side_tokens = owner_token, tuple(side_tokens)
        self.max_steps = max_steps
        self.ruleset = ruleset
        self.schema = schema_for_ruleset(ruleset)
        if reward_config is None: reward_config = AdvancedRewardConfig() if ruleset == "advanced" else RewardConfig()
        if isinstance(reward_config, AdvancedRewardConfig) and ruleset != "advanced":
            raise ValueError("reward_v2 needs the advanced ruleset")
        self.reward_config = reward_config
        self.step_index = 0
        self.category = "created"
        self.seeds: dict[str, Any] = {}
        self.raw: dict | None = None
        self.stats: list[dict] = []
        self.returns = [0.0, 0.0]
        self.last_transition: LiveTransition | None = None
        self._last_request: dict | None = None
        self._result: dict = {}

    @property
    def done(self) -> bool:
        return self.category in ("natural", "truncated", "failed", "closed")

    def _observations(self) -> dict[str, AgentObservation]:
        return {AGENTS[i]: encode_observation(self.raw, i, self.fighters, self.schema) for i in range(2)}

    def reset(self, seed: int, *, policy_seeds: tuple[int, int] | None = None) -> dict[str, AgentObservation]:
        """Start an episode with an explicit uint64 seed (0 included). Policy seeds default to MatchSession's."""
        if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 2**64:
            raise ValueError("seed must be an explicit unsigned 64-bit integer")
        policy_seeds = tuple(policy_seeds) if policy_seeds is not None else policy_seeds_for(int(seed))
        r = self.client.request("reset", session=self.id, seed=int(seed), policy_seeds=[int(p) for p in policy_seeds])
        self.raw = _decode_observation(r["observation"])
        self.stats = [_decode_stats(s) for s in r["stats"]]
        self.seeds = r["seeds"]; self.step_index = 0; self.category = r["category"]
        self.returns = [0.0, 0.0]; self.last_transition = None; self._last_request = None; self._result = {}
        return self._observations()

    def step(self, actions: Mapping[str, Any], *, timeout: float | None | str = "default") -> LiveTransition:
        """Submit this client's actions for the current step (keys ``fighter_0`` / ``fighter_1``).

        Actions are schema-1 actions (MultiDiscrete vector, ego-centric dict or FighterCommand); they are
        converted with the facing of the same pre-action observation, exactly as in MatchSession. The
        call returns when the server has applied the step, i.e. once every external side has submitted.
        """
        unknown = set(actions) - {AGENTS[i] for i in self.sides}
        if unknown: raise ValueError(f"This client does not control {sorted(unknown)}; it controls {[AGENTS[i] for i in self.sides]}")
        if self.raw is None: raise RuntimeError("reset() before step()")
        if self.done: raise RuntimeError(f"The episode is over ({self.category}); reset() first")
        payload = {}
        for name, action in actions.items():
            side = AGENTS.index(name)
            payload[str(side)] = _command_json(to_native(action, self.raw["fighters"][side]["facing"], self.schema),
                                               self.schema == 2)
        request = {"session": self.id, "step": self.step_index, "actions": payload}
        self._last_request = request
        return self._apply(self.client.request("step", timeout=timeout, **request))

    def frame(self, width: int = 84, height: int = 84, *, camera: str = "arena", aspect: str = "crop",
              hud: bool = False, markers: bool = True, background: bool = True) -> np.ndarray:
        """The current state rendered by the server (session created with ``render=True``): uint8 (H, W, 3).
        Read-only: fetching frames never advances the simulation. Width and height are 16..256."""
        import base64
        r = self.client.request("frame", session=self.id, width=width, height=height, camera=camera, aspect=aspect,
                                hud=hud, markers=markers, background=background)
        if r.get("encoding") != "rgb8-base64": raise RuntimeError("Unsupported frame encoding")
        h, w, c = int(r["height"]), int(r["width"]), int(r["channels"])
        data = base64.b64decode(r["data"], validate=True)
        if (h, w, c) != (height, width, 3) or len(data) != h * w * c: raise RuntimeError("Frame size mismatch")
        out = np.frombuffer(data, dtype=np.uint8).reshape(h, w, c).copy()
        out.flags.writeable = False
        return out

    def retry_last(self, *, timeout: float | None | str = "default") -> LiveTransition:
        """Resend the last step request after a lost response; the server never applies it twice."""
        if self._last_request is None: raise RuntimeError("No step request to retry")
        r = self.client.request("step", timeout=timeout, **self._last_request)
        if not r.get("replayed") and r["transition"]["step"] != self._last_request["step"] + 1:
            raise RuntimeError("Unexpected server state after retry")
        if r.get("replayed") and self.last_transition is not None and \
                self.last_transition.info["step"] == r["transition"]["step"]:
            return self.last_transition
        return self._apply(r)

    def _apply(self, response: dict) -> LiveTransition:
        t = response["transition"]
        previous = self.raw
        self.raw = _decode_observation(t["observation"])
        stats = [_decode_stats(s) for s in t["stats"]]
        terminated, truncated = bool(t["terminated"]), bool(t["truncated"])
        winner = self.raw["winner"]
        if isinstance(self.reward_config, AdvancedRewardConfig):
            rewards = tuple(self.reward_config.transition(self.stats[i], stats[i],
                            self.raw["fighters"][i]["stamina"] - previous["fighters"][i]["stamina"],
                            winner, i, terminated, previous.get("advanced"), self.raw.get("advanced")) for i in range(2))
        else:
            rewards = tuple(self.reward_config.transition(self.stats[i], stats[i],
                            self.raw["fighters"][i]["stamina"] - previous["fighters"][i]["stamina"],
                            winner, i, terminated) for i in range(2))
        self.stats = stats; self.returns = [self.returns[i] + rewards[i] for i in range(2)]
        self.step_index = t["step"]; self.category = t["category"]; self._result = t["result"]
        info = {"category": t["category"], "steps": t["step"], "step": t["step"], "seeds": deepcopy(self.seeds),
                "result": t["result"], "stats": deepcopy(stats), "events": t["events"], "commands": t["commands"],
                "hash": t["hash"], "replayed": bool(response.get("replayed")), "trace": t.get("trace")}
        transition = LiveTransition(self._observations(), {AGENTS[i]: rewards[i] for i in range(2)},
                                    terminated, truncated, info)
        self.last_transition = transition
        return transition

    def sync(self) -> dict[str, AgentObservation] | None:
        """Adopt the session's current state (after ``attach`` or after another client reset it).

        Returns the current observations, or None before the first reset. Rewards of this client are
        accumulated from here on (``returns`` restarts at 0 when a new episode is adopted)."""
        state = self.observe()
        new_episode = state.get("seeds") != (self.seeds or None) or state["step"] < self.step_index
        self.raw, self.stats = state["observation"], state["stats"]
        self.step_index, self.category = state["step"], state["category"]
        if new_episode:
            self.seeds = state.get("seeds") or {}
            self.returns = [0.0, 0.0]; self.last_transition = None; self._last_request = None
        self._result = state["result"] if state["category"] not in ("created", "running") else {}
        return self._observations() if state["category"] != "created" else None

    def observe(self) -> dict:
        r = self.client.request("observe", session=self.id)
        return {**r, "observation": _decode_observation(r["observation"]), "stats": [_decode_stats(s) for s in r["stats"]]}

    def result(self) -> dict:
        return dict(self._result) if self._result else self.client.request("observe", session=self.id)["result"]

    def pause(self) -> None: self.client.request("pause", session=self.id)
    def resume(self) -> None: self.client.request("resume", session=self.id)

    def save_trace(self) -> str:
        """Ask the server to write the recorded trace into its trace directory; returns the file name."""
        return self.client.request("save_trace", session=self.id)["trace"]

    def close(self) -> str | None:
        """Close the session (owner only). Returns the saved trace file name, if recording."""
        if self.category == "closed": return None
        r = self.client.request("close", session=self.id)
        self.category = "closed"
        return r.get("trace")


def play_live_match(match: LiveMatch, agents: Mapping[str, Any], seed: int, *, max_seconds: float | None = None) -> dict:
    """Play one episode with plug-in agents (``reset/act/close``) for this client's sides.

    Agents are reset with the same policy seeds MatchSession would use, and receive the observation of
    the same pre-action state; the server applies all actions of a step together.
    """
    observations = match.reset(seed)
    policy = match.seeds["policies"]
    for name, agent in agents.items():
        side = AGENTS.index(name)
        agent.reset(policy[side], {"side": side, "fighters": match.fighters, "seeds": deepcopy(match.seeds)})
    latencies = {name: [] for name in agents}
    start = time.perf_counter()
    while not match.done:
        actions = {}
        for name, agent in agents.items():
            t0 = time.perf_counter(); actions[name] = agent.act(observations[name])
            latencies[name].append(time.perf_counter() - t0)
        observations = match.step(actions).observations
        if max_seconds is not None and time.perf_counter() - start > max_seconds:
            raise TimeoutError("play_live_match exceeded max_seconds")
    return {"category": match.category, "steps": match.step_index, "result": match.result(),
            "returns": list(match.returns), "seeds": deepcopy(match.seeds),
            "latency_mean_seconds": {n: (float(np.mean(v)) if v else None) for n, v in latencies.items()}}
