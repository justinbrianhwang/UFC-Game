# Live simulation protocol, versions 1 and 2

Version 2 (2.4.0) adds ruleset selection and the advanced ruleset's observation block, command fields
and state hash. Everything in version 1 is unchanged; a 2.4.0 server accepts both (see "Versioning").

The local simulation server (`ufc-server`, or the game started with `--live`) exposes the C++
`FightEnv` over a small, versioned, line-based protocol. This document is the contract; the Python
client `ufc_env.client` implements it. Implementation: `include/LiveServer.h`, `src/LiveServer.cpp`.

Everything runs on the user's computer. The server listens on a loopback address only; it is not a
hosted service and has no notion of accounts.

## Transport

- TCP on an IPv4 loopback address (`127.0.0.1` by default, any `127.x.x.x`, or `localhost`). Binding to
  any other address is refused.
- One JSON object per line (UTF-8, terminated by `\n`; a trailing `\r` is ignored). Responses are written
  the same way and are always ASCII (non-ASCII characters are `\u` escaped).
- A line may be at most **65,536 bytes** (`max_message_bytes` in the `hello` response). A longer line is
  answered with `message_too_large` and the connection is closed.
- At most 16 connections and 16 sessions by default (`--max-connections` up to 32, `--max-sessions` up to
  64). A connection beyond the limit receives a `limit` error and is closed; during a connection flood at
  most 16 such connections wait for their error at a time, further ones are closed without a reply.
  Creating a session beyond the limit fails with `limit`.
- Bounded memory per connection and session: incoming lines are capped as below, a client that does not
  read its responses is disconnected once 16 MiB are queued for it, a session holds one match (a match
  ends by its round limit) and its trace, and the viewer event queue keeps at most 512 events.
- Tokens are 128-bit random values. They are only sent to the client that created or attached the session;
  they never appear in `sessions` or `observe` responses, error messages, server output or trace files.
  A token stops working when its session is closed or removed after the reattach timeout; session ids are
  never reused by the same server.
- The parser is strict: duplicate keys, trailing data, invalid escapes or UTF-8, `NaN`/`Infinity` and
  nesting deeper than 16 levels are rejected. No request can load or write an arbitrary file, run a
  command or deserialize code (there is no pickle anywhere).

## Requests and responses

```json
{"id": 7, "op": "step", "session": "s1", "step": 120, "actions": {"0": { ... }}}
{"id": 7, "ok": true, "transition": { ... }, "replayed": false}
{"id": 7, "ok": false, "error": {"code": "stale_step", "message": "..."}}
```

`id` is chosen by the client (an integer, a string of at most 64 characters, or omitted/`null`) and is
echoed. `op` selects the operation. A rejected request never changes any state.

The first request of a connection must be `hello`; anything else is answered with `not_hello` and the
connection is closed. A connection that sends no `hello` within 10 s is closed (`handshake_timeout`).

## Operations

| op | who | fields | result |
|---|---|---|---|
| `hello` | any | `protocol` (= 1), `client` (name, optional) | server, `engine_version`, `build_id`, schema versions, `control_dt`, `max_message_bytes`, `recording` |
| `ping` | any | | `{}` |
| `sessions` | any | | list of session summaries (never tokens) |
| `create` | any | `fighter_a`, `fighter_b` (roster 0..7), `rounds` (1..5, default 3), `max_steps` (default 20000), `controllers` (two of `"external"`, `"native:<Easy\|Normal\|Hard\|Champion>[:adaptive]"`), `names` (display names), `claim` (which external sides the creator controls, default both), `record`; at least one controller must be external | `session`, `owner_token`, `side_tokens`, `controllers` |
| `attach` | any | `session`, `token`, `name` | `role` (`owner` / `side`), `sides`, `summary` |
| `reset` | owner | `session`, `seed` (uint64, **required**, 0 allowed), `policy_seeds` (two uint64, optional) | `step` = 0, `observation`, `hash`, `seeds`, `stats`, `category` |
| `step` | side controller | `session`, `step`, `actions` (`{"0": command}` and/or `{"1": command}`) | `transition` (when the step has been applied), `replayed` |
| `observe` | any | `session` | summary, `observation`, `hash`, `stats`, `result`, `seeds` (after the first reset) |
| `pause` / `resume` | owner | `session` | `paused` |
| `save_trace` | owner | `session` | `trace` (file name in the server's trace directory), `steps` |
| `close` | owner | `session` | `trace` (if one was saved) |

### Ownership and tokens

`create` returns an **owner token** and one **side token** per external side. Tokens are 128-bit random
values from the operating system; the server never logs them or writes them to traces. The creating
connection is the owner and, unless `claim` says otherwise, controls all external sides. Another
connection takes a side with `attach` and that side's token. Attaching with the owner token restores
the owner role and those sides the creator claimed that nobody else holds at that moment; it never
takes a side from another connection. A side can be controlled by only one connection at a time
(`side_in_use`). Rights belong to the connection: requests do not repeat the token. A rejected
`attach` changes nothing. A client that attaches to a running session adopts its current state with
`observe` (the Python client does this in `attach()` and `LiveMatch.sync()`).

### Seeds

`reset` requires an explicit seed. The native match seed is `native_seed_for(seed)` (the same mapping as
the SDK). Server-side native AI controllers are seeded with `native_seed_for(policy_seeds[side])`. The
Python client sends the policy seeds `MatchSession` derives (`SeedSequence(seed).spawn(3)`), so a live
match equals the corresponding `MatchSession` match; without `policy_seeds` the server uses
SplitMix64(seed + 1) and SplitMix64(seed + 2).

## The synchronous step

The session holds a monotonic step index `t` (0 after `reset`). A `step` request names the index of the
observation it was computed from and carries the commands of one or both external sides:

1. Validation, all before anything changes: the session is running and not paused; `step == t`; every
   listed side is external and controlled by this connection; every command is valid; a side that has
   already submitted an action for `t` submits the same action again (a duplicate) and not a different
   one (`conflict`).
2. The actions are stored as pending for step `t`. The response is deferred.
3. When every external side has a pending action, the server computes the native sides' commands from
   the same pre-action state, applies **both** commands in exactly one `FightEnv::step(a, b, 1/60 s)` (with
   the engine's internal substeps), increments `t`, and answers every waiting request with the same
   transition.

Waiting for a client never advances the simulation: simulated time is a function of applied steps only,
independent of inference time, network delay or rendering.

### Retries, duplicates and stale requests

| request | result |
|---|---|
| `step == t`, valid | stored; answered when the step is applied |
| same side, same action, `step == t`, before the step is applied | treated as a duplicate; answered too, applied once |
| same side, different action, `step == t` | `conflict` |
| `step == t - 1` with exactly the actions that produced `t` (a network retry), from the connection controlling those sides | the cached transition, `replayed: true`; nothing is applied |
| `step == t - 1` with other actions, or `step < t - 1` | `stale_step` |
| `step > t` | `future_step` |
| episode over | `episode_over` (the retry of the final step is still answered from the cache) |
| before the first `reset` | `not_reset` |
| paused | `paused` |

A duplicate request can never advance the simulation twice.

### Commands (actions on the wire)

A command uses screen coordinates, exactly as stored in traces:

```json
{"moveDir": -1.0, "fastStep": false, "guard": true, "slip": false, "duck": false,
 "hasAttack": false, "attack": 0, "special": false}
```

All eight fields are required; booleans must be JSON booleans; `attack` is an integer 0..10; `moveDir` is
finite in [-1, 1]. The Python client converts schema-1 actions (MultiDiscrete vector, ego-centric dict or
`FighterCommand`) with the facing of the same pre-action observation, as `MatchSession` does.

In an advanced session (protocol 2) every command additionally requires `"switchStance"` and `"feint"`
(JSON booleans) and `"grapple"` (integer 0..12, `GrappleAction`, see
[ACTION_SCHEMA_V2.md](ACTION_SCHEMA_V2.md)). The same three fields in a Legacy session are refused as
unknown fields (`invalid_action`), so neither format is ever reinterpreted as the other.

### Observations, statistics, transitions

`observation` is the raw `FightEnv` observation (both fighters, round, clock, phase, result fields);
floats are written with 9 significant digits, which round-trips every float32 exactly, and the client
rounds them back to float32 before encoding the schema-1 vector. `hash` is the 64-bit FNV-1a state hash
used in traces (16 hex digits). In an advanced session the observation also has an `"advanced"` object
(position, clinch control, ground position and top side, submission, and per fighter stance, switch
progress, cage distance, visible attempt and held-transition progress, recovery), statistics have a
`"grappling"` object, and `hash` is the trace-schema-2 hash (`hashObservationV2`, which also covers the
hidden advanced timers). A transition contains `session`, `step`, `observation`, `hash`,
`events` (hits, blocks, knockdowns, ...), `stats` (per side), `commands` (both applied commands,
including the native AI's), `terminated`, `truncated`, `category`, `result` and `trace`.

Categories: `running`, `natural` (the fight ended), `truncated` (`max_steps` applied without a result),
`failed` (see below). Rewards are not computed by the server; the client computes them with its
`RewardConfig`, from the same statistics as `MatchSession`.

## Pause, reset, close, disconnects and timeouts

- **pause / resume** (owner): while paused, `step` requests are refused with `paused`; nothing advances.
- **reset** (owner): starts a new episode at any time; requests waiting for the old episode are answered
  with `session_reset`.
- **close** (owner): removes the session; waiting requests get `session_closed`.
- **Disconnect:** when a controlling connection closes, its pending (not yet applied) actions are
  discarded and its side becomes unattached. **No other policy is substituted** and nothing advances.
  The side can be re-attached with its token. If the session has an unattached controller for longer
  than the reattach timeout (default 120 s, `--reattach-timeout`), it fails with
  `controller_disconnected` and is removed.
- **Action timeout** (off by default, `--action-timeout S`): if a step has been started by one side and
  is still incomplete after S seconds, the session fails with `action_timeout`; waiting requests get
  `session_failed`. Without it, a step waits indefinitely (simulated time is frozen meanwhile).
- **Server shutdown** (Ctrl+C, or closing the game window in live mode): clients see the connection
  close; recorded sessions are saved first (a partial trace of the applied steps, which replays and
  verifies).
- Client-side timeouts (`SimulationClient(timeout=...)`, `step(timeout=...)`) only stop waiting; they
  never change the session. After a lost response, resend the same request (`LiveMatch.retry_last()`).

## Recording

With a trace directory (`ufc-server --trace-dir DIR`, `UFC_Championship --live-trace-dir DIR`) a session
created with `record: true` records every applied step. The trace is written to
`DIR/<session>-e<episode>.ufctrace` when the episode ends, on `save_trace`, `close`, a new `reset`,
failure or server shutdown (saving again rewrites the same file with the steps so far). The name is
generated by the server, never taken from a request, so a client cannot choose a path; if a file of that
name already exists (for example from an earlier server run, whose session ids also started at `s1`), a
suffix is added (`s1-e1-2.ufctrace`) instead of replacing it. Clients only learn the file name. Traces are ordinary `.ufctrace` files
(schema 1): `ufc-eval replay`, `ufc-watch` and the game's `--replay` verify them.

## Error codes

`bad_json`, `bad_request`, `not_hello`, `protocol_mismatch`, `handshake_timeout`, `unknown_op`,
`unknown_session`, `unauthorized`, `side_in_use`, `limit`, `invalid_action`, `not_external`,
`stale_step`, `future_step`, `conflict`, `not_reset`, `episode_over`, `paused`, `recording_disabled`,
`message_too_large`, `session_reset`, `session_closed`, `session_failed`, `protocol_required` (protocol 2
needed: selecting a ruleset, or any request about an advanced session from a protocol-1 connection).

## Versioning

`hello` carries `protocol`; a 2.4.0 server accepts 1 and 2 and answers with the requested version
(anything else is refused with `protocol_mismatch` and the connection is closed). A protocol-2 hello
response adds `rulesets` (`["legacy", "advanced"]`), `schemas` (`{"legacy": 1, "advanced": 2}`) and
`advanced_ruleset_version`. `create` accepts `"ruleset": "legacy" | "advanced"` on protocol 2 only
(default Legacy); session summaries report `ruleset`. A protocol-1 connection keeps the 2.3.0 messages
and can only use Legacy sessions; requests about an advanced session are refused with
`protocol_required`. A 2.3.x server speaks protocol 1 only: connect with
`SimulationClient(..., protocol=1)`. Additive fields in responses do not change the version; any change
to request semantics, step rules or command format does. Observation schema 1 and action schema 1 are
unchanged by the protocol.
