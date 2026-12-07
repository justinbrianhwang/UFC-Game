# Multimodal and language-model agents

## Observation conditions

`state`, `rgb`, `multimodal` and `semantic` observations ([VISUAL_OBSERVATIONS.md](VISUAL_OBSERVATIONS.md))
are different observation conditions, not equal information:

- the state vector has exact numbers (health, timers, progress) that an image shows only approximately or
  not at all (without `hud`, health is not drawn);
- an image shows things the vector does not encode directly (the exact pose of each sprite frame,
  positions as pixels);
- the semantic text is built only from the public state vector, so it never contains more than the vector.

Results under different conditions must be reported as such. All conditions are public: none includes the
opponent's submitted command, hidden random state or the built-in AI's intentions. The built-in native AI
reads the engine directly and is a privileged reference, not an equal-information opponent.

## Semantic observations

`ufc_env.semantic.describe(observation)` (and `observation_mode="semantic"`) produces a deterministic
English description: round and clock, distance, both fighters' health, stamina, state, visible attack
phase and, under the advanced ruleset, stance, visible attempts, held transitions, cage proximity,
position, ground role and submission progress. Example (advanced, standing):

```
Round 1 of 3, 59.5 s left. Distance 109 px. You: health 100, stamina 56, idle, orthodox, attempting
takedown (26%). Opponent: health 100, stamina 100, idle, orthodox. Position: standing.
```

## Local LLM / VLM adapter (`ufc_env.llm`)

`LocalModelPolicy(model, every=6, timeout=2.0, use_image=False, fallback="hold")` turns any local model
into an agent:

- `model(inputs) -> str` receives `{"text", "image", "side", "step", "instructions"}`; you supply this
  callable (for example a function that queries a model you run yourself). Nothing is downloaded and no
  commercial API is involved.
- The model is called every `every` control steps; the parsed action is held in between. Simulated time
  never waits for the model: a synchronous `MatchSession` simply calls the agent once per step.
- **Trust boundary.** The callable is trusted code (like any agent plugin). Its output is untrusted text:
  `parse_action` accepts one keyword or one JSON object with only `move`, `guard`, `strike` and (schema 2)
  `grapple`, `feint`, `stance_switch`; anything else, longer than 2,000 characters or of the wrong type is
  rejected. Output is never executed, evaluated or used as a path.
- A call that raises, returns invalid text or exceeds `timeout` keeps the previous action (`hold`) or uses
  the no-op (`noop`); every outcome is counted in `stats` with per-call latency. A timed-out call cannot be
  cancelled in Python; while it is still running no new call is started (bounded resources).

`KeywordModel` is a deterministic scripted stand-in that reads the semantic text. It is **not a language
model**; it only exercises the interface (`examples/local_model_agent.py`).

**Not executed for this release:** no real LLM or VLM was run through the adapter (none was selected or
downloaded); the interface, parsing, timeouts and fallbacks were tested with scripted callables only.

## Image policies

The model zoo ([MODEL_ZOO.md](MODEL_ZOO.md)) contains CNN, ViT and multimodal PPO policies that consume
these observations. Image-only policies receive no structured state (`rgb` mode).
