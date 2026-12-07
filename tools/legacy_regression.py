"""Legacy-ruleset regression against earlier released results (read-only inputs).

    python tools/legacy_regression.py --baseline DIR --out NEW_DIR [--workers 8] [--checkpoint]

DIR holds the published v2.2.x artifacts:
  release220/check/*.ufctrace                         the v2.2.0 example traces
  corrected_reference/matches.jsonl                   the corrected v2.2.1 reference rows (384 unique gameplay ids)
  v220_artifact/extracted/runs/ppo_shaped_1m/         the v2.2.0 PPO checkpoint, manifest and evaluation rows

Checks (all under the default Legacy ruleset):
  1. every v2.2.0 trace replays and verifies;
  2. the reference benchmark (examples/benchmark_reference.toml) is re-run and every row is compared with the
     corrected rows by gameplay id, field by field (timing fields excluded);
  3. with --checkpoint (needs stable-baselines3 + torch): the v2.2.0 PPO checkpoint, with the reward
     configuration recorded in its v2.2.0 manifest, reproduces its evaluation matches field by field.
The inputs are hashed before and after; they are never written. Exit code 0 only if everything matches.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys

FIELDS = ("category", "outcome_a", "outcome_b", "method", "round", "simulated_seconds", "steps", "stats_a", "stats_b",
          "return_a", "return_b")
REPO = Path(__file__).resolve().parents[1]


def tree_hash(paths: list[Path]) -> str:
    h = hashlib.sha256()
    for p in sorted(paths):
        h.update(p.name.encode()); h.update(p.read_bytes())
    return h.hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--baseline", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--checkpoint", action="store_true")
    args = ap.parse_args()
    from ufc_env import _core
    from ufc_env.evaluation import load_config, run_evaluation

    base: Path = args.baseline
    ck = base / "v220_artifact" / "extracted" / "runs" / "ppo_shaped_1m"
    inputs = [p for p in list((base / "release220" / "check").glob("*.ufctrace")) +
              list((base / "corrected_reference").iterdir()) + list(ck.rglob("*.*")) if p.is_file()]
    before = tree_hash(inputs)
    args.out.mkdir(parents=True, exist_ok=False)
    report: dict = {"engine_version": _core.ENGINE_VERSION, "build_id": _core.build_id(), "ruleset": "legacy"}
    traces = sorted((base / "release220" / "check").glob("*.ufctrace"))
    rows = [{"trace": t.name.split("__")[-1], **{k: v for k, v in _core.replay_and_verify(str(t)).items()
                                                 if k in ("verified", "steps", "step_count")}} for t in traces]
    report["v220_traces"] = {"verified": sum(r["verified"] for r in rows), "total": len(rows), "rows": rows}
    old = {}
    for line in (base / "corrected_reference" / "matches.jsonl").read_text(encoding="utf-8").splitlines():
        r = json.loads(line); old[r["gameplay_id"]] = r
    m = run_evaluation(load_config(REPO / "examples" / "benchmark_reference.toml"), args.out / "reference", workers=args.workers)
    new = [json.loads(l) for l in (args.out / "reference" / "matches.jsonl").read_text(encoding="utf-8").splitlines()]
    identical = sum(1 for r in new if r["gameplay_id"] in old and all(r[f] == old[r["gameplay_id"]][f] for f in FIELDS))
    unique = {r["gameplay_id"] for r in new}
    report["reference"] = {"status": m["status"], "workers": m["workers"], "rows": len(new), "unique_gameplay_ids": len(unique),
                           "corrected_rows": len(old), "identical_rows": identical,
                           "unique_identical": len({r["gameplay_id"] for r in new if r["gameplay_id"] in old and
                                                    all(r[f] == old[r["gameplay_id"]][f] for f in FIELDS)})}
    ok = report["v220_traces"]["verified"] == len(rows) and report["reference"]["unique_identical"] == len(old)
    if args.checkpoint:
        m220 = json.loads((ck / "evaluation" / "manifest.json").read_text(encoding="utf-8"))
        cfg = {"agents": {"ppo": {"class": "ufc_env.agents:SB3PolicyAgent", "checkpoint": str(ck / "model.zip")},
                          "opponent": {"class": "ufc_env.agents:NativeAIAgent", "kwargs": {"difficulty": "Easy"}}},
               "matchups": [{"agent_a": "ppo", "agent_b": "opponent", "fighters_a": [0], "fighters_b": [1]}],
               "seeds": [20000, 20001, 20002], "side_swap": True, "max_steps": 14000,
               "reward": m220["config"].get("reward")}
        m2 = run_evaluation(cfg, args.out / "checkpoint", workers=2)
        got = [json.loads(l) for l in (args.out / "checkpoint" / "matches.jsonl").read_text(encoding="utf-8").splitlines()]
        v220 = {(r["root_seed"], r["a_side"]): r for r in
                (json.loads(l) for l in (ck / "evaluation" / "matches.jsonl").read_text(encoding="utf-8").splitlines())}
        same = sum(1 for r in got if (r["root_seed"], r["a_side"]) in v220 and
                   all(r[f] == v220[(r["root_seed"], r["a_side"])][f] for f in FIELDS))
        report["checkpoint_v220"] = {"status": m2["status"], "matches": len(got), "v220_rows": len(v220), "identical": same}
        # every re-run match must equal its v2.2.0 row (the v2.2.0 file also holds other matchups)
        ok = ok and len(got) == 6 and same == len(got)
    report["inputs_unchanged"] = tree_hash(inputs) == before
    ok = ok and report["inputs_unchanged"]
    report["passed"] = ok
    (args.out / "legacy_regression.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k != "v220_traces"} | {"v220_traces": {k: v for k, v in report["v220_traces"].items() if k != "rows"}}, indent=1))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
