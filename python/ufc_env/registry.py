"""``ufc-models``: a local JSON registry of agents/models for experiments (no server, no account).

The registry is one JSON file (default ``~/.ufc_env/models.json``; override with ``--registry`` or the
``UFC_MODEL_REGISTRY`` environment variable). Each entry describes how to build an agent (a
``module:Class`` plug-in, its kwargs and optional checkpoint) plus metadata: version, algorithm,
architecture, checkpoint SHA-256, schema versions, reward and training configuration, training seed,
supported devices, information access ("public_observation" or "privileged") and a description.

Built-in entries (scripted agent, native AI at every difficulty, adaptive native AI) are always
available and cannot be changed. Removing an entry never deletes files. Registering a class imports
it: plug-in modules and checkpoints are trusted local code and data; nothing is downloaded.

Use a registered model in an evaluation configuration with ``[agents.NAME] model = "registry-name"``.
"""
from __future__ import annotations

import argparse
import copy
from datetime import datetime, timezone
import hashlib
import importlib
import json
import os
from pathlib import Path
import sys
from typing import Any

from .schema import ACTION_SCHEMA_VERSION, OBSERVATION_SCHEMA_VERSION, SDK_VERSION, RULESETS, schema_for_ruleset

REGISTRY_VERSION = 1
ACCESS = ("public_observation", "privileged")
META_FIELDS = ("version", "algorithm", "architecture", "description", "training_config", "training_seed",
               "supported_devices", "information_access", "reward_config", "author", "ruleset")
# copied from a model-zoo manifest (model.manifest.json) when a checkpoint is registered
ZOO_FIELDS = ("family", "model_version", "ruleset", "observation_mode", "observation_schema", "action_schema",
              "mask_semantics", "history_window", "parameters", "training_seed", "requested_timesteps",
              "training_opponents", "n_envs", "fighters", "side", "seed_partitions", "versions", "device", "status")


def _builtins() -> dict[str, dict]:
    entries = {"scripted": {"class": "ufc_env.agents:ScriptedAgent", "algorithm": "scripted approach-and-jab",
                            "information_access": "public_observation", "supported_devices": ["cpu"],
                            "description": "Simple scripted baseline using only the public observation."},
               "noop": {"class": "ufc_env.agents:NoopAgent", "algorithm": "no-op", "information_access": "public_observation",
                        "supported_devices": ["cpu"], "description": "Never acts (sanity baseline)."}}
    for difficulty in ("Easy", "Normal", "Hard", "Champion"):
        for adaptive in (False, True):
            name = f"native-{difficulty.lower()}" + ("-adaptive" if adaptive else "")
            entries[name] = {"class": "ufc_env.agents:NativeAIAgent",
                             "kwargs": {"difficulty": difficulty, "adaptive": adaptive},
                             "algorithm": "built-in game AI" + (" with adaptive layer" if adaptive else ""),
                             "information_access": "privileged", "supported_devices": ["cpu"],
                             "description": "Reference opponent; reads the full simulator state (privileged)."}
    for name, cls, desc in (("random", "ufc_env.zoo.baselines:RandomAgent", "Uniform random actions (not mask-aware)."),
                            ("rule-based", "ufc_env.zoo.baselines:RuleBasedAgent", "Documented hand-written public-observation strategy."),
                            ("public-adaptive", "ufc_env.zoo.baselines:PublicAdaptiveAgent",
                             "Rule-based strategy adapting to the opponent's observed habits (public observation).")):
        entries[name] = {"class": cls, "algorithm": desc.split(" (")[0].rstrip("."), "information_access": "public_observation",
                         "supported_devices": ["cpu"], "description": desc}
    for entry in entries.values():
        entry.update(source="builtin", observation_schema_version=OBSERVATION_SCHEMA_VERSION,
                     action_schema_version=ACTION_SCHEMA_VERSION, rulesets=list(RULESETS))
    return entries


def default_path() -> Path:
    env = os.environ.get("UFC_MODEL_REGISTRY")
    return Path(env) if env else Path.home() / ".ufc_env" / "models.json"


def file_sha256(path: str | Path) -> str:
    with Path(path).open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


class ModelRegistry:
    def __init__(self, path: str | Path | None = None):
        self.path = Path(path) if path else default_path()

    # ------------------------------------------------------------------ storage
    def _load(self) -> dict:
        if not self.path.is_file():
            return {"registry_version": REGISTRY_VERSION, "models": {}}
        data = json.loads(self.path.read_text(encoding="utf-8"))
        if data.get("registry_version") != REGISTRY_VERSION:
            raise ValueError(f"Unsupported registry version in {self.path}")
        return data

    def _save(self, data: dict) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        temporary = self.path.with_suffix(self.path.suffix + ".tmp")
        temporary.write_text(json.dumps(data, indent=2, ensure_ascii=True, sort_keys=True) + "\n", encoding="utf-8")
        os.replace(temporary, self.path)

    # ------------------------------------------------------------------ queries
    def entries(self) -> dict[str, dict]:
        merged = _builtins()
        for name, entry in self._load()["models"].items():
            merged[name] = {**entry, "source": "registry"}
        return merged

    def get(self, name: str) -> dict:
        entries = self.entries()
        if name not in entries:
            raise KeyError(f"No model named {name!r} (see `ufc-models list`)")
        return copy.deepcopy(entries[name])

    def spec(self, name: str) -> dict:
        """The agent spec (``class`` / ``kwargs`` / ``checkpoint``) used by evaluation configurations."""
        entry = self.get(name)
        spec = {"class": entry["class"]}
        if entry.get("kwargs"): spec["kwargs"] = dict(entry["kwargs"])
        if entry.get("checkpoint"): spec["checkpoint"] = entry["checkpoint"]
        return spec

    # ------------------------------------------------------------------ changes
    def register(self, name: str, class_path: str, *, checkpoint: str | None = None, kwargs: dict | None = None,
                 replace: bool = False, **meta) -> dict:
        if not name or name in _builtins():
            raise ValueError(f"{name!r} is empty or a built-in name")
        if set(meta) - set(META_FIELDS):
            raise ValueError(f"Unknown metadata fields: {sorted(set(meta) - set(META_FIELDS))}")
        data = self._load()
        if name in data["models"] and not replace:
            raise ValueError(f"{name!r} is already registered (use update, or replace=True)")
        cls = _import_class(class_path)
        access = meta.get("information_access") or ("privileged" if getattr(cls, "privileged", False) else "public_observation")
        if access not in ACCESS:
            raise ValueError(f"information_access must be one of {ACCESS}")
        entry = {"class": class_path, "kwargs": dict(kwargs or {}), "information_access": access,
                 "observation_schema_version": OBSERVATION_SCHEMA_VERSION, "action_schema_version": ACTION_SCHEMA_VERSION,
                 "registered_with_sdk": SDK_VERSION, "registered_at": _now(), "updated_at": _now()}
        if checkpoint:
            path = Path(checkpoint).resolve()
            if not path.is_file(): raise FileNotFoundError(f"Checkpoint not found: {checkpoint}")
            entry["checkpoint"] = str(path)
            entry["checkpoint_sha256"] = file_sha256(path)
            manifest = path.with_suffix(".manifest.json")
            if manifest.is_file():        # SB3 / model-zoo checkpoints carry a manifest
                m = json.loads(manifest.read_text(encoding="utf-8"))
                if m.get("checkpoint_sha256") and m["checkpoint_sha256"] != entry["checkpoint_sha256"]:
                    raise ValueError("The checkpoint differs from the hash in its manifest (file changed after training)")
                for key in ("observation_schema_version", "action_schema_version"):
                    if key in m: entry[key] = m[key]
                for key in ZOO_FIELDS:
                    if key in m and m[key] is not None: entry[key] = m[key]
                if m.get("action_catalogue"):
                    entry["action_catalogue"] = {k: m["action_catalogue"][k] for k in ("version", "size", "action_schema")}
                if m.get("visual"): entry["visual"] = {k: m["visual"].get(k) for k in ("shape", "camera", "view", "grayscale")}
                entry.setdefault("reward_config", m.get("reward_config"))
                for src, dst in (("algorithm", "algorithm"), ("policy", "architecture"), ("training_seed", "training_seed")):
                    if src in m: entry[dst] = m[src]
                entry["training_config"] = {k: m[k] for k in ("hyperparameters", "requested_timesteps", "actual_timesteps",
                                                              "opponent", "fighters", "side", "n_envs", "device") if k in m}
        entry.update({k: v for k, v in meta.items() if v is not None})
        problems = _compatibility(entry)
        if problems: raise ValueError("Incompatible model: " + "; ".join(problems))
        entry["content_id"] = _content_id(entry)
        for other, existing in data["models"].items():      # same immutable content under another name: record it
            if other != name and existing.get("content_id") == entry["content_id"]:
                entry["same_content_as"] = other
        data["models"][name] = entry
        self._save(data)
        return self.get(name)

    def update(self, name: str, **changes) -> dict:
        data = self._load()
        if name not in data["models"]: raise KeyError(f"{name!r} is not a registered (non built-in) model")
        if set(changes) - set(META_FIELDS) - {"checkpoint", "kwargs"}:
            raise ValueError(f"Cannot update {sorted(set(changes) - set(META_FIELDS) - {'checkpoint', 'kwargs'})}")
        entry = data["models"][name]
        if "checkpoint" in changes:
            path = Path(changes.pop("checkpoint")).resolve()
            if not path.is_file(): raise FileNotFoundError(f"Checkpoint not found: {path}")
            entry["checkpoint"], entry["checkpoint_sha256"] = str(path), file_sha256(path)
        if changes.get("information_access") not in (None, *ACCESS):
            raise ValueError(f"information_access must be one of {ACCESS}")
        entry.update({k: v for k, v in changes.items() if v is not None})
        entry["updated_at"] = _now()
        self._save(data)
        return self.get(name)

    def remove(self, name: str) -> dict:
        """Remove the registry entry only; checkpoint files are never deleted."""
        data = self._load()
        if name not in data["models"]: raise KeyError(f"{name!r} is not a registered (non built-in) model")
        entry = data["models"].pop(name)
        self._save(data)
        return entry

    def validate(self, name: str) -> dict:
        entry = self.get(name)
        problems = _compatibility(entry)
        try: _import_class(entry["class"])
        except Exception as exc: problems.append(f"class {entry['class']} cannot be imported: {exc}")
        if entry.get("checkpoint"):
            path = Path(entry["checkpoint"])
            if not path.is_file(): problems.append("checkpoint file is missing")
            elif entry.get("checkpoint_sha256") and file_sha256(path) != entry["checkpoint_sha256"]:
                problems.append("checkpoint SHA-256 differs from the registered hash (file changed)")
        return {"model": name, "valid": not problems, "problems": problems}


def _now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def _import_class(class_path: str):
    module, sep, cls = class_path.partition(":")
    if not sep or not module or not cls: raise ValueError("class must look like package.module:ClassName")
    obj = getattr(importlib.import_module(module), cls)
    for method in ("reset", "act", "close"):
        if not callable(getattr(obj, method, None)): raise TypeError(f"{class_path} has no {method}() method")
    return obj


def _content_id(entry: dict) -> str:
    """Stable identity of what the entry runs: class, kwargs and checkpoint content (not names or paths)."""
    blob = json.dumps({"class": entry.get("class"), "kwargs": entry.get("kwargs") or {},
                       "checkpoint_sha256": entry.get("checkpoint_sha256")}, sort_keys=True)
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()


def _compatibility(entry: dict) -> list[str]:
    """Schemas must be those of the entry's ruleset (Legacy: 1, advanced: 2); built-ins support both."""
    problems = []
    if entry.get("source") == "builtin": return problems
    ruleset = entry.get("ruleset", "legacy")
    if ruleset not in RULESETS: return [f"unknown ruleset {ruleset!r}"]
    schema = schema_for_ruleset(ruleset)
    if entry.get("observation_schema_version") != schema:
        problems.append(f"observation schema {entry.get('observation_schema_version')} != {schema} ({ruleset})")
    if entry.get("action_schema_version") != schema:
        problems.append(f"action schema {entry.get('action_schema_version')} != {schema} ({ruleset})")
    return problems


def resolve_models(config: dict, registry: ModelRegistry | None = None) -> dict:
    """Replace ``{model = "name"}`` agent tables by their registered spec; record the entries used.

    The registry metadata goes to ``config["model_registry"]`` (it is not part of the gameplay identity;
    the spec and the checkpoint hash are).
    """
    used = {}
    for agent, spec in config.get("agents", {}).items():
        if isinstance(spec, dict) and "model" in spec:
            if set(spec) - {"model"}: raise ValueError(f"agents.{agent}: use either model = \"...\" or class/kwargs, not both")
            registry = registry or ModelRegistry()
            entry = registry.get(spec["model"])
            config["agents"][agent] = registry.spec(spec["model"])
            used[agent] = {"model": spec["model"], **{k: entry.get(k) for k in
                           ("version", "algorithm", "architecture", "checkpoint_sha256", "information_access", "source",
                            "family", "ruleset", "observation_mode", "content_id", "parameters")}}
            ruleset = config.get("ruleset", "legacy")
            supported = entry.get("rulesets") or [entry.get("ruleset", "legacy")]
            if ruleset not in supported:
                raise ValueError(f"agents.{agent}: model {spec['model']!r} supports {supported}, the configuration uses {ruleset!r}")
    if used: config["model_registry"] = {"path": str((registry or ModelRegistry()).path), "agents": used}
    return config


def main(argv=None) -> int:
    # like `python -m`, resolve plug-in modules (module:Class) from the current directory too
    if os.getcwd() not in sys.path: sys.path.insert(0, os.getcwd())
    p = argparse.ArgumentParser(prog="ufc-models", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--registry", default=None, help="registry JSON file (default: $UFC_MODEL_REGISTRY or ~/.ufc_env/models.json)")
    sub = p.add_subparsers(dest="command", required=True)
    reg = sub.add_parser("register"); reg.add_argument("name"); reg.add_argument("--class", dest="class_path", required=True)
    reg.add_argument("--checkpoint"); reg.add_argument("--kwargs", default="{}", help="JSON object")
    for f in ("version", "algorithm", "architecture", "description", "author"): reg.add_argument(f"--{f}")
    reg.add_argument("--training-seed", type=int); reg.add_argument("--devices", default=None, help="e.g. cpu,cuda")
    reg.add_argument("--information-access", choices=ACCESS); reg.add_argument("--replace", action="store_true")
    sub.add_parser("list")
    for name in ("show", "remove", "validate", "spec"):
        sp = sub.add_parser(name); sp.add_argument("name")
    up = sub.add_parser("update"); up.add_argument("name"); up.add_argument("--set", action="append", default=[],
                                                                           help="field=value (value parsed as JSON if possible)")
    up.add_argument("--checkpoint")
    a = p.parse_args(argv)
    registry = ModelRegistry(a.registry)
    try:
        if a.command == "register":
            entry = registry.register(a.name, a.class_path, checkpoint=a.checkpoint, kwargs=json.loads(a.kwargs),
                                      replace=a.replace, version=a.version, algorithm=a.algorithm, architecture=a.architecture,
                                      description=a.description, author=a.author, training_seed=a.training_seed,
                                      supported_devices=a.devices.split(",") if a.devices else None,
                                      information_access=a.information_access)
            print(json.dumps(entry, indent=1)); return 0
        if a.command == "list":
            for name, e in registry.entries().items():
                print(f"{name:28} {e.get('source'):8} {e.get('information_access', ''):19} {e['class']}"
                      f"{'  ' + e['checkpoint_sha256'][:12] if e.get('checkpoint_sha256') else ''}")
            return 0
        if a.command == "show": print(json.dumps(registry.get(a.name), indent=1)); return 0
        if a.command == "spec": print(json.dumps(registry.spec(a.name))); return 0
        if a.command == "remove":
            entry = registry.remove(a.name)
            print(f"removed {a.name} from {registry.path}" + (f" (checkpoint kept: {entry['checkpoint']})" if entry.get("checkpoint") else ""))
            return 0
        if a.command == "validate":
            result = registry.validate(a.name); print(json.dumps(result, indent=1)); return 0 if result["valid"] else 1
        if a.command == "update":
            changes = {}
            for item in a.set:
                key, _, value = item.partition("=")
                try: changes[key.replace("-", "_")] = json.loads(value)
                except json.JSONDecodeError: changes[key.replace("-", "_")] = value
            if a.checkpoint: changes["checkpoint"] = a.checkpoint
            print(json.dumps(registry.update(a.name, **changes), indent=1)); return 0
    except (KeyError, ValueError, FileNotFoundError, TypeError, ImportError) as exc:
        print(f"ufc-models: {exc}", file=sys.stderr); return 2
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
