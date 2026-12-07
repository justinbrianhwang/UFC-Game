# Local model registry

`ufc-models` keeps a small JSON file that names the agents and models you evaluate, so experiment
configurations can say `model = "my-ppo-v3"` instead of repeating classes, checkpoints and keyword
arguments. It is a local file: no database server, account or download is involved.

- File: `~/.ufc_env/models.json` by default; `--registry PATH` or the `UFC_MODEL_REGISTRY` environment
  variable selects another one (for example one per project, kept next to the experiment).
- Built-in entries are always present and read-only: `scripted`, `noop`, `native-easy`, `native-normal`,
  `native-hard`, `native-champion` and the same four with `-adaptive`. The native entries are marked
  `privileged` (they read the full simulator state).
- `remove` deletes only the registry entry; model files are never deleted or moved.
- Registering imports the plug-in class to check that it has `reset`, `act` and `close`. Plug-in modules
  and checkpoints are **trusted local code and data**; nothing is downloaded and nothing is sandboxed.

## Commands

```bash
ufc-models list
ufc-models register my-ppo --class ufc_env.agents:SB3PolicyAgent --checkpoint runs/ppo/model.zip \
    --version 1.0 --description "PPO MLP, reward_v1 with damage shaping" --devices cpu
ufc-models show my-ppo
ufc-models update my-ppo --set description="retrained" --checkpoint runs/ppo2/model.zip
ufc-models validate my-ppo        # schema versions, importable class, checkpoint present and unchanged
ufc-models spec my-ppo            # the agent spec used by ufc-eval
ufc-models remove my-ppo          # the checkpoint file stays where it is
```

A checkpoint is stored with its absolute path and SHA-256. For checkpoints written by the examples the
manifest next to the checkpoint (`model.manifest.json`) fills in the schema versions, reward
configuration, algorithm, architecture, training seed and training configuration automatically.
`validate` reports a changed file (hash mismatch) or a schema version that this SDK cannot use.

Stored fields: `class`, `kwargs`, `checkpoint`, `checkpoint_sha256`, `version`, `algorithm`,
`architecture`, `observation_schema_version`, `action_schema_version`, `reward_config`,
`training_config`, `training_seed`, `supported_devices`, `information_access`
(`public_observation` / `privileged`), `description`, `author`, `registered_at`, `updated_at`,
`registered_with_sdk`.

## Using registered models in experiments

```toml
[agents.candidate]
model = "my-ppo"            # resolved from the registry when the configuration is loaded

[agents.reference]
model = "native-hard"
```

`ufc-eval plan` / `run` resolve these to ordinary agent specs. The run manifest records which registry
entry each agent came from (`config.model_registry`: version, algorithm, checkpoint hash, information
access). The gameplay identity of a match uses the resolved spec and the checkpoint's content hash, not
the registry name, so renaming an entry does not change results or identities.

## Model-zoo checkpoints and rulesets (2.4.0)

Registering a model-zoo checkpoint (`model.zip` / `model.pt` next to its `model.manifest.json`) copies the
manifest's family, ruleset, observation mode and schema, action schema, catalogue, visual spec, history
window, training seed and budget, opponents, seed partitions and dependency versions into the entry. The
checkpoint's SHA-256 must equal the hash in its manifest; a file changed after training is refused.

- `content_id`: SHA-256 of the class, its arguments and the checkpoint content (not names or paths). Two
  names for the same content are recorded with `same_content_as`.
- Rulesets: an entry's schemas must be those of its ruleset (Legacy 1, advanced 2); built-in agents support
  both. An evaluation, league or benchmark whose `ruleset` the model does not support is refused before any
  match runs. Entries without a `ruleset` key (all 2.2.x / 2.3.0 registries) are Legacy entries.
- Built-in public baselines are registered as `random`, `rule-based` and `public-adaptive`.

## Models that are not PyTorch

The registry and the evaluation runner work with any class that follows the agent interface:

```python
class MyAgent:
    privileged = False                      # True only if it reads more than the public observation
    def __init__(self, checkpoint, **kwargs): ...   # load weights with any framework
    def reset(self, seed, metadata): ...           # new episode; seed = this agent's policy seed
    def act(self, observation): ...                # AgentObservation -> schema-1 action
    def close(self): ...
```

`examples/numpy_policy_agent.py` is a complete example with weights in a NumPy `.npz` file:

```bash
cd examples
python numpy_policy_agent.py --write-demo-weights runs/linear.npz
ufc-models register linear-demo --class numpy_policy_agent:LinearPolicyAgent --checkpoint runs/linear.npz \
    --algorithm linear --version 0.1
```

`ufc-models` and `ufc-eval` resolve `module:Class` from the current directory (like `python -m`) and from
`PYTHONPATH`; evaluation workers use the same import path.

Verified: register, list, update, validate (including a detected checkpoint change), remove without
deleting the file, and an evaluation run using registry names for both a custom NumPy model and the
native AI (2 workers) — see [SDK_VERIFICATION.md](SDK_VERIFICATION.md).
