# Live simulation: control a running match from Python

Since 2.3.0 a Python program can control either or both fighters of a match that is simulated by a
local server, and watch it in the game window while it runs. Everything runs on your computer; no
account, hosted service, API key or GPU is needed.

```text
your Python agents --(ufc_env.client, protocol 1 or 2, 127.0.0.1)--> local server --> C++ FightEnv (one per match)
                                                                   |
                                         headless: ufc-server      |   graphical: UFC_Championship --live
                                                                   +--> the game draws that same FightEnv
```

- One authoritative `FightEnv` per match lives in the server. The game's live mode **is** the server: it
  hosts the sessions in its own process and draws the session's actual state. It never re-simulates
  commands on its own, so the picture cannot drift from the simulation.
- Rendering never advances the simulation. Only client step requests do, one fixed 1/60 s control step
  each; if a policy is slow, simulated time stands still and the window says so.
- The direct, in-process APIs (`MatchSession`, Gymnasium, PettingZoo, `ufc-eval`) are unchanged and remain
  the fastest way to train and evaluate. The live server is for interactive and multi-process control.
- Protocol details: [PROTOCOL.md](PROTOCOL.md).

## Install

```bash
pip install .                                       # 2.4.0 from a source checkout (or a 2.4.0 wheel file)
```

The graphical mode needs the game package (Windows `.zip` / Ubuntu `.tar.gz`); the headless server only
needs the Python wheel.

## Start a server

Headless:

```bash
ufc-server --port 8765                        # Ctrl+C to stop
ufc-server --port 8765 --trace-dir traces     # also allow recording
```

In the game window (watch the match while your model plays):

```bash
UFC_Championship --live --live-port 8765 --live-trace-dir traces
```

The window shows "LIVE SIMULATION - listening on 127.0.0.1:8765" until a client creates a session, then the
fight: health, stamina, round, clock, outcome, the connected policy names and their controllers
(`external` or `native:<level>`, marked as privileged reference), connection status, the session step,
steps per second and the policy wait time. "WAITING FOR POLICY ... (SIMULATED TIME FROZEN)" appears when
the server has been waiting for an action for more than 0.25 s. `--live-exit` closes the game when the
last session has been closed. Closing the window stops the server (connected clients see the
connection close; recorded sessions are saved first).

## Connect your model

```python
from ufc_env.client import SimulationClient

with SimulationClient(port=8765) as client:
    match = client.create_match(fighter_a=0, fighter_b=1, rounds=3,
                                controllers=("external", "native:Hard"),     # your model vs the built-in AI
                                names=("my model", "native Hard"))
    observations = match.reset(seed=42)                                     # explicit seed, 0 allowed
    while not match.done:
        action = my_model.act(observations["fighter_0"])                    # schema-1 action
        transition = match.step({"fighter_0": action})
        observations = transition.observations
    print(match.category, match.result(), match.returns)
    match.close()
```

- `observations["fighter_i"]` is an `AgentObservation` (schema 1: `.vector`, `.to_dict()`), identical to
  what `MatchSession` gives for the same state.
- `transition` has `observations`, `rewards` (computed with your `RewardConfig`, default `reward_v1`),
  `terminated`, `truncated` and `info` (`category`, `step`, `result`, `stats`, `events`, `commands`,
  `hash`, `seeds`, `replayed`, `trace`).
- `match.done` is true for `natural`, `truncated`, `failed` and `closed`.
- With `controllers=("external", "external")` and one client you submit both actions per step:
  `match.step({"fighter_0": a0, "fighter_1": a1})`.
- `ufc_env.client.play_live_match(match, {"fighter_0": agent}, seed=...)` runs any plug-in agent
  (`reset/act/close`, e.g. `SB3PolicyAgent`) for an episode.

Working examples (both verified against a local server):

```bash
python examples/live_agent.py --port 8765 --opponent native:Hard --seed 42      # your agent vs native AI
python examples/live_two_models.py --port 8765                                   # two models, two connections
```

### Two programs, one match

```python
owner = SimulationClient(port=8765)
match = owner.create_match(2, 6, controllers=("external", "external"), claim=(True, False))
token = match.side_tokens[1]                  # give this to the other program
# --- other program ---
other = SimulationClient(port=8765).attach(match.id, token, name="model B")
```

The owner calls `reset`; the other program calls `match.sync()` to adopt the started episode (it gets the
observations and the episode seeds), then each program submits its own side's actions with `step`. A step is applied
only when both actions for that step have arrived; both were computed from the same pre-action state,
so neither side gains anything by answering first.

### Errors you may see

`ProtocolError.code` is the server's error code: `stale_step` / `future_step` (your step index does not
match the session), `conflict` (a different action for a side that already acted), `unauthorized` (you
do not control that side), `paused`, `episode_over`, `session_failed` (e.g. `action_timeout`),
`invalid_action`. After a timeout or a lost response call `match.retry_last()`: the server returns the
already applied transition instead of applying it again.

## Information access

External policies only receive the public schema-1 observation. `native:*` controllers are the game's
built-in AI and read the full simulator state; they are privileged reference opponents, shown as such
in the window and in the registry. The viewer reads more state than a policy (it needs it to draw), but
nothing of it is sent to clients.

## Advanced rules, frames and protocol 2 (2.4.0)

```python
from ufc_env.client import SimulationClient

with SimulationClient(port=8765) as c:              # says protocol 2 in hello (a 2.3.x server needs protocol=1)
    m = c.create_match(6, 7, controllers=("external", "native:Hard"), ruleset="advanced",
                       record=True, render=True)
    obs = m.reset(seed=11)
    while not m.done:
        t = m.step({"fighter_0": {"moveDir": 1, "grapple": "clinch_enter"}})   # action schema 2
        obs = t.observations
    frame = m.frame(84, 84)                          # uint8 (84, 84, 3) of the current state, read-only
```

- `ruleset="advanced"` needs protocol 2; a protocol-1 connection cannot attach to an advanced session
  (`protocol_required`). Legacy sessions keep working for protocol-1 and protocol-2 clients alike.
- Advanced observations carry the shared grappling state (position, ground position and top side,
  submission, stances, cage distance); `info["hash"]` is the v2 state hash (hidden state included).
- `render=True` keeps a server-side renderer for `frame()` (16..256 px per side, base64 RGB, bounded by the
  message size limit). Fetching frames never advances the match. The game window (`--live`) hosts the same
  server, so advanced sessions are drawn there with the advanced presentation.
- Rewards are computed by the client from the statistics and observations the server sends, with the same
  `RewardConfig` / `AdvancedRewardConfig` code as `MatchSession`, so live and direct rewards are identical.

Cross-interface check (`tools/cross_interface_check.py`): one seeded action sequence per ruleset and seed,
both sides submitting simultaneously, replayed through `MatchSession` (state, RGB and multimodal
observations), PettingZoo, the headless server (with and without an observer polling `observe` and `frame`),
the standalone C++ `trace_verify` and the game's live mode. Per-step state hashes, rewards, events, final
statistics, result and termination category were identical on every path (results in
[SDK_VERIFICATION.md](SDK_VERIFICATION.md#v240-release-candidate-verification)). Two representation details:
the protocol sends float32 values as 9-significant-digit text, which round-trips float32 exactly (the
comparison casts both sides to float32), and the live grappling statistics are a 24-field subset of the
native 30 fields.

## Recording and replay

`create_match(..., record=True)` (server started with a trace directory) records the match;
`transition.info["trace"]` names the file when the episode ends. Verify or watch it:

```bash
ufc-eval replay traces/s1-e1.ufctrace
ufc-watch traces/s1-e1.ufctrace --game PATH/TO/UFC_Championship --wait     # exit code 0 = verified
```

## Determinism

A live match equals the `MatchSession` match with the same seed and the same actions (same observation
vectors, rewards, statistics, outcome and per-step state hashes); the test suite checks this, and a trace
recorded live matches the trace recorded by `MatchSession` byte for byte after the header. This holds
within one build; bitwise equality across operating systems and compilers is observed for the builds in
[SDK_VERIFICATION.md](SDK_VERIFICATION.md), not guaranteed in general.

## Robustness checks

`tools/live_stress.py` runs `ufc-server` as a separate process with 16 recording sessions played to the end
in parallel, one connection sending 20,000 malformed requests and another thread opening 60 connections.
On Windows 11 and on Ubuntu 24.04 all 16 traces verified, every malformed request was answered, the 17th
session was refused with `limit`, no token appeared in the server output or the traces, and the server's
memory stayed at about 40-45 MB (start, peak and end within 3.5 MB of each other). Edge cases such as lost
replies, resends on a new connection, conflicting actions, simultaneous submissions, expired tokens and trace
files that already exist are covered by `python/tests/test_live_hardening.py`; limits and token handling are
described in [PROTOCOL.md](PROTOCOL.md#transport).

## Limitations

- Local only: loopback TCP, no remote hosting or authentication beyond session tokens. Tokens are compared
  with ordinary string comparison (not constant-time); the server is meant for a single trusted computer.
- One step per round trip: a live match is slower than in-process simulation. Measured with
  `tools/live_throughput.py` (scripted agent vs native Hard, one client): Windows 11 2,494 steps/s live vs
  4,868 in-process; Ubuntu 24.04 (WSL2) 3,095 vs 6,028 - still about 40-50 times real time. Use `ufc-eval`
  or the Gymnasium environments for bulk work.
- The game window shows the most recently active session; other sessions run normally but are not drawn.
- The game window has no in-window controls for sessions; pause/reset/close come from the owning client.
