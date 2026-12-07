# Custom fictional fighters

UFC-Game v2.4.0 can load additional **fictional** fighters from small JSON definitions. A definition only
selects values inside fixed bounds: it cannot contain code, file paths, URLs or assets, and it is validated by
the C++ core before it is used (the same validator serves the game, the Python SDK and replay traces).

Two examples ship in [`examples/fighters/`](../examples/fighters/): `kai_storm.json` (a southpaw volume
striker) and `rhea_vance.json` (a submission grappler).

Custom fighters must be fictional. Do not create definitions that imitate a real person by name, nickname or
likeness.

## Format (`ufc-fighter-1`)

```json
{
  "format": "ufc-fighter-1",
  "id": "kai_storm",
  "name": "Kai Storm",
  "short_name": "Storm",
  "nickname": "The Squall",
  "archetype": "volume_striker",
  "stance": "southpaw",
  "description": "Fictional fighter: fast southpaw volume striker",
  "stats": {"power": 78, "speed": 92, "stamina": 90, "defense": 80, "grappling": 70},
  "look": {"skin": "#c68e6a", "hair": "#1a1410", "trunks": "#1e5bd6", "trim": "#f2f2f2", "gloves": "#101010",
           "hair_style": 4, "beard": 0, "tattoos": false, "bulk": 0.95},
  "special": {"name": "Squall Flurry", "kind": "strikes",
              "sequence": ["jab", "cross", "body_punch", "low_kick"], "cooldown": 8}
}
```

| Field | Rule |
|---|---|
| `format` | must be `"ufc-fighter-1"` |
| `id` | 3..32 characters, only `a-z`, `0-9` and `_`; must not be a built-in fighter id |
| `name` | required, at most 40 characters; `short_name` (20) and `nickname` (32) are optional |
| `archetype` | `pressure_boxer`, `counter_striker`, `pocket_boxer`, `all_rounder`, `volume_striker`, `power_striker`, `grappler` or `wrestler` (drives the built-in AI style) |
| `stance` | `orthodox` (default) or `southpaw`; under the advanced rules this is the starting stance |
| `description` | optional, at most 120 characters |
| `stats` | exactly `power`, `speed`, `stamina`, `defense`, `grappling`, integers 50..100 |
| `look` | optional: colours as `#rrggbb` (`skin`, `hair`, `trunks`, `trim`, `gloves`), `hair_style` 0..4, `beard` 0..2, `tattoos` true/false, `bulk` 0.90..1.15 |
| `special` | `name` (40), optional `description`, `kind` = `strikes` (with a `sequence` of 2..4 of `jab`, `cross`, `hook`, `uppercut`, `body_punch`, `low_kick`, `middle_kick`, `high_kick`), `takedown` or `submission`; `cooldown` 6..12 s |

Unknown fields, wrong types, out-of-range values and files larger than 16 KiB are rejected with a message
that names the problem. At most 64 custom fighters can be registered in one process.

### Preset class

A definition is **standard** when every stat is in 60..95 and the five stats total at most 440 (comparable
to the built-in roster); otherwise it is **experimental**. The class is reported by the SDK
(`describe(index)["preset_class"]`) so that results with out-of-band fighters can be kept apart from standard
ones; report it with any result that uses custom fighters. It does not change the rules.

### Identity

The validator produces a canonical form of the definition (fixed key order, no whitespace). Two
fingerprints are derived from it:

* the C++ core reports an FNV-1a 64-bit fingerprint (used inside traces);
* the Python SDK reports the SHA-256 of the canonical text (`describe(index)["sha256"]`), which evaluation
  and registry outputs use for provenance.

Registering the same content twice returns the same roster index; registering a *different* definition
with an id that is already used is refused.

## In the game

Put definition files in a `custom_fighters/` folder next to `UFC_Championship(.exe)` or in the working
directory. They are loaded at start-up in file-name order and appear after the eight built-in fighters on the
fighter-select screen (the card row scrolls). Invalid files are skipped and the reason is written to the log;
the game never stops because of a bad definition.

Painted sprites are optional: if `assets/fighters/<id>/` contains PNG frames named like a built-in
fighter's (`idle.png`, ...), they are used; otherwise the fighter is drawn by the procedural figure renderer
using the `look` colours.

Custom fighters can be picked in quick fights (vs CPU), versus, training and exhibition (AI vs AI) matches. The championship and
tournament modes keep the eight built-in fighters. Fights that involve a custom fighter are not added to the career records, mastery or
achievements (those stay tied to the built-in roster).

## In the Python SDK

```python
from ufc_env import MatchSession
from ufc_env.fighters import register_fighter, describe, index_of

kai = register_fighter("examples/fighters/kai_storm.json")      # roster index, 8 or above
rhea = register_fighter("examples/fighters/rhea_vance.json")
print(describe(kai)["preset_class"], describe(kai)["sha256"])

session = MatchSession(kai, rhea, seed=7, ruleset="advanced")
```

Roster indices of custom fighters are **local to the process** (they depend on registration order). In
configuration files, refer to custom fighters by id and list the definition files:

```toml
custom_fighters = ["examples/fighters/kai_storm.json", "examples/fighters/rhea_vance.json"]
fighters = ["kai_storm", "rhea_vance"]
```

`ufc-eval` registers the listed files in every worker process, resolves ids to indices there, and includes
the SHA-256 of every definition (by id) in the configuration identity, so a changed definition changes the
identity of the run.

## Traces and replays

A trace whose fighters include custom fighters carries their canonical definitions in an optional
`fighter_defs` header. Replaying the trace (`trace_verify`, `ufc-eval replay`, `UFC_Championship --replay`)
registers those definitions first, so a trace stays self-contained and verifiable on another machine. A
definition in a trace that conflicts with an already-registered fighter of the same id is refused rather
than silently replaced.
