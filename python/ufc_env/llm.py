"""Optional adapter for researcher-supplied LOCAL language / vision-language models (docs/MULTIMODAL_AGENTS.md).

Trust boundary: the model callable is code you supply and run locally (trusted, like any agent plugin). Its
OUTPUT is untrusted text: it is parsed strictly into an action (a small JSON object or one keyword) and never
executed, evaluated or used as a path or command. No model is downloaded and no network service is called by
this module. ``KeywordModel`` is a deterministic scripted stand-in that exercises the interface; it is not a
language model and its results say nothing about real model behaviour.
"""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, TimeoutError as FutureTimeout
import json
import re
import time
from typing import Any, Callable

from .agents import NoopAgent
from .schema import ATTACKS, GRAPPLE_ACTIONS
from .semantic import describe

MAX_OUTPUT_CHARS = 2000
MOVES = {"forward": 1, "back": -1, "none": 0}
STRIKES = tuple(a for a in ATTACKS if a not in ("none",))
KEYWORDS = {"advance": {"move": "forward"}, "retreat": {"move": "back"}, "block": {"guard": True},
            "wait": {}, **{s: {"strike": s} for s in STRIKES}, **{g: {"grapple": g} for g in GRAPPLE_ACTIONS if g != "none"}}


class ModelOutputError(ValueError):
    """The model's text is not a valid action."""


def parse_action(text: Any, schema: int = 2) -> dict:
    """Strictly parse model output into an ego-centric action dict (schema 1 or 2).

    Accepted: one keyword (``KEYWORDS``) or a JSON object with only the keys move (forward/back/none),
    guard (bool), strike (technique name or none), grapple (schema 2: action name), feint (schema 2: bool,
    fakes ``strike``) and stance_switch (schema 2: bool). Anything else raises ModelOutputError.
    """
    if not isinstance(text, str): raise ModelOutputError("model output must be text")
    if len(text) > MAX_OUTPUT_CHARS: raise ModelOutputError("model output too long")
    stripped = text.strip()
    match = re.search(r"\{.*\}", stripped, re.S)
    if match is None:
        word = stripped.lower().strip(" .!\"'`")
        if word not in KEYWORDS: raise ModelOutputError(f"unknown keyword {word[:40]!r}")
        data = dict(KEYWORDS[word])
    else:
        try: data = json.loads(match.group(0))
        except json.JSONDecodeError as exc: raise ModelOutputError(f"invalid JSON: {exc.msg}") from exc
        if not isinstance(data, dict): raise ModelOutputError("JSON must be an object")
    allowed = {"move", "guard", "strike"} | ({"grapple", "feint", "stance_switch"} if schema == 2 else set())
    extra = set(data) - allowed
    if extra: raise ModelOutputError(f"unknown field(s) {sorted(extra)}")
    action: dict = {}
    move = data.get("move", "none")
    if move not in MOVES: raise ModelOutputError("move must be forward, back or none")
    action["moveDir"] = MOVES[move]
    for key, out in (("guard", "guard"), ("feint", "feint"), ("stance_switch", "switchStance")):
        if key in data:
            if not isinstance(data[key], bool): raise ModelOutputError(f"{key} must be true or false")
            action[out] = data[key]
    strike = data.get("strike", "none")
    if strike != "none":
        if strike not in STRIKES: raise ModelOutputError("unknown strike")
        action["hasAttack"] = not action.get("feint", False)
        action["attack"] = ATTACKS.index(strike) - 1
    elif action.get("feint"):
        raise ModelOutputError("feint needs a strike to fake")
    if "grapple" in data:
        if data["grapple"] not in GRAPPLE_ACTIONS: raise ModelOutputError("unknown grapple action")
        action["grapple"] = data["grapple"]
    return action


class LocalModelPolicy(NoopAgent):
    """Agent that asks a local model every ``every`` control steps and holds the parsed action in between.

    ``model(inputs: dict) -> str`` receives ``{"text": semantic description, "image": uint8 array or None,
    "side": 0/1, "step": n, "instructions": allowed output format}``. A call that raises, times out
    (``timeout`` seconds) or returns invalid text keeps the previous action (``fallback="hold"``) or uses
    the no-op (``"noop"``); every outcome is counted. While a timed-out call is still running, no new call
    is started (bounded resources). Latency is measured around each call.
    """
    privileged = False

    def __init__(self, model: Callable[[dict], str], *, every: int = 6, timeout: float = 2.0,
                 use_image: bool = False, fallback: str = "hold"):
        if not callable(model): raise TypeError("model must be callable")
        if isinstance(every, bool) or not isinstance(every, int) or not 1 <= every <= 600: raise ValueError("every must be 1..600")
        if not 0 < timeout <= 600: raise ValueError("timeout must be in (0, 600]")
        if fallback not in ("hold", "noop"): raise ValueError("fallback must be hold or noop")
        self.model, self.every, self.timeout, self.use_image, self.fallback = model, every, timeout, use_image, fallback
        self.executor = ThreadPoolExecutor(max_workers=1, thread_name_prefix="ufc-local-model")
        self.pending = None

    def reset(self, seed: int, metadata: dict[str, Any]) -> None:
        self.schema = int(metadata.get("action_schema", 1)) if isinstance(metadata, dict) else 1
        self.side = metadata.get("side", 0) if isinstance(metadata, dict) else 0
        self.step = 0
        self.action: dict = {}
        self.stats = {"calls": 0, "parsed": 0, "invalid": 0, "errors": 0, "timeouts": 0, "skipped_busy": 0,
                      "latencies": []}

    def act(self, observation) -> dict:
        if self.step % self.every == 0:
            if self.pending is not None and not self.pending.done():
                self.stats["skipped_busy"] += 1
            else:
                text = observation.text if observation.text is not None else describe(observation)
                inputs = {"text": text, "image": observation.image if self.use_image else None, "side": self.side,
                          "step": self.step, "instructions": self.instructions()}
                start = time.perf_counter(); self.stats["calls"] += 1
                self.pending = self.executor.submit(self.model, inputs)
                try:
                    output = self.pending.result(timeout=self.timeout)
                    self.stats["latencies"].append(time.perf_counter() - start)
                    self.action = parse_action(output, self.schema); self.stats["parsed"] += 1
                except FutureTimeout:
                    self.stats["timeouts"] += 1
                    if self.fallback == "noop": self.action = {}
                except ModelOutputError:
                    self.stats["invalid"] += 1
                    if self.fallback == "noop": self.action = {}
                except Exception:
                    self.stats["errors"] += 1
                    if self.fallback == "noop": self.action = {}
        self.step += 1
        return dict(self.action)

    def instructions(self) -> str:
        extra = ', "grapple": one of ' + "/".join(GRAPPLE_ACTIONS) + ', "feint": bool, "stance_switch": bool' if self.schema == 2 else ""
        return ('Reply with one JSON object: {"move": "forward"|"back"|"none", "guard": bool, "strike": one of '
                + "/".join(("none",) + STRIKES) + extra + "} or one keyword.")

    def close(self) -> None:
        self.executor.shutdown(wait=False, cancel_futures=True)


class KeywordModel:
    """Deterministic scripted stand-in for a language model (NOT a model): reads the semantic text."""
    def __call__(self, inputs: dict) -> str:
        t = inputs["text"]
        distance = float(re.search(r"Distance (\d+)", t).group(1))
        if "you are on top" in t: return '{"grapple": "control"}'
        if "on the bottom" in t: return '{"grapple": "escape"}'
        if "opponent controls it" in t: return '{"grapple": "disengage"}'
        if "clinch" in t: return '{"grapple": "control", "strike": "uppercut"}'
        if distance > 160: return "advance"
        if "Opponent: " in t and "(startup)" in t.split("Opponent: ")[1]: return "block"
        return '{"move": "none", "strike": "jab"}'
