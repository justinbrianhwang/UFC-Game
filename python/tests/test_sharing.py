"""Sharing must preserve results and replay commands while removing local paths."""
import csv
import hashlib
import io
import json
from pathlib import Path

import pytest

from ufc_env import _core
from ufc_env import sharing
from ufc_env.sharing import export_results


def _write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=True), encoding="utf-8")


def _snapshot(directory):
    return {path.relative_to(directory).as_posix(): path.read_bytes()
            for path in directory.rglob("*") if path.is_file() and not path.is_symlink()}


@pytest.fixture
def result_run(tmp_path):
    source = tmp_path / "private-run"
    source.mkdir()
    paths = [r"C:\Users\Private User\models\policy.zip",
             "/home/private-researcher/models/policy.zip",
             "\\\\private-server\\private-share\\models\\policy.zip",
             "/Users/\ud669\uc120\uc900/research/model.zip",
             "file:///home/private-researcher/model.zip"]
    raw_config = 'checkpoint = "' + paths[0] + '"\n# private raw configuration comment'
    agents = {"model": {"spec": {"class": "example.agent:Model", "checkpoint": paths[0]},
                        "checkpoint_sha256": "a" * 64}}
    metadata = {"config_source": raw_config, "paths": paths,
                "nested": [{paths[1]: paths[2]}], "encoded": json.dumps({"path": paths[3]}, ensure_ascii=True)}
    manifest = {"engine_version": "2.2.0", "sdk_version": "2.2.1", "build_id": "original-build",
                "git_commit": "b" * 40, "completed_matches": 1, "agents": agents,
                "config": {"agents": {"model": agents["model"]["spec"]}, "seeds": [0, 99]},
                "config_source": raw_config, "metadata": metadata,
                "error": "OSError while reading " + paths[0]}
    _write_json(source / "manifest.json", manifest)
    _write_json(source / "source_manifest.json", manifest)
    _write_json(source / "correction.json", {"source_directory": paths[1], "original_rows": 4,
                                             "unique_configurations": 1, "source_engine_version": "2.2.0"})
    row = {"id": "m000000", "root_seed": 0, "native_seed": _core.native_seed_for(0),
           "category": "truncated", "outcome_a": None, "outcome_b": None,
           "simulated_seconds": 0.25, "return_a": -0.5, "steps": 150,
           "trace": "traces/m000000.ufctrace", "error": "missing: " + paths[2],
           "stats_a": {"landed": 7, "damage_dealt": 31.25}, "metadata": metadata}
    (source / "matches.jsonl").write_text(json.dumps(row, ensure_ascii=True) + "\n", encoding="utf-8")
    (source / "excluded_duplicates.jsonl").write_text(json.dumps({**row, "duplicate_of": "m000000"}) + "\n", encoding="utf-8")
    with (source / "matches.csv").open("w", encoding="utf-8", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=list(row))
        writer.writeheader()
        writer.writerow({key: json.dumps(value, ensure_ascii=True) if isinstance(value, (dict, list)) else value
                         for key, value in row.items()})
    _write_json(source / "summary.json", {"matches": 1, "categories": {"truncated": 1},
                                         "stats": {"damage": 31.25}})
    (source / "summary.md").write_text("Private raw markdown: " + paths[0], encoding="utf-8")
    (source / "models.zip").write_bytes(b"PRIVATE MODEL WEIGHTS")
    (source / "original-results.zip").write_bytes(b"PRIVATE ORIGINAL ARCHIVE")
    (source / "notes.txt").write_text("Private extra file", encoding="utf-8")
    traces = source / "traces"
    traces.mkdir()
    env = _core.FightEnv(0, 1)
    env.reset(_core.native_seed_for(0))
    env.start_recording(paths[1], json.dumps(metadata, ensure_ascii=True))
    for _ in range(150):
        env.step(_core.FighterCommand(), _core.FighterCommand())
    env.save_trace(str(traces / "m000000.ufctrace"))
    return source, paths, manifest, row


def test_export_sanitizes_artifacts_and_preserves_results(result_run, tmp_path):
    source, paths, manifest, row = result_run
    before = _snapshot(source)
    out = tmp_path / "shared"
    report = export_results(source, out)
    assert _snapshot(source) == before
    assert report == json.loads((out / "export_report.json").read_text())
    assert report["models_included"] is False
    assert report["simulation_rerun"] is False
    assert not (out / "models.zip").exists()
    assert not (out / "original-results.zip").exists()
    assert not (out / "notes.txt").exists()
    for name, details in report["source_files"].items():
        assert details["sha256"] == hashlib.sha256(before[name]).hexdigest()
    for name, details in report["exported_files"].items():
        assert details["sha256"] == hashlib.sha256((out / name).read_bytes()).hexdigest()
    for data in _snapshot(out).values():
        text = data.decode("utf-8")
        for private in paths:
            assert private not in text
            assert json.dumps(private, ensure_ascii=True)[1:-1] not in text
        assert "private raw configuration comment" not in text
        assert "Private raw markdown" not in text
    shared = json.loads((out / "manifest.json").read_text())
    for key in ("engine_version", "sdk_version", "build_id", "git_commit", "completed_matches"):
        assert shared[key] == manifest[key]
    assert shared["agents"]["model"]["checkpoint_sha256"] == "a" * 64
    checkpoint = shared["agents"]["model"]["spec"]["checkpoint"]
    assert checkpoint.startswith("[absolute-path-")
    assert checkpoint == shared["config"]["agents"]["model"]["checkpoint"]
    assert shared["shared_export"]["config_is_sanitized_reference"] is True
    assert shared["error"] == "[error text omitted from shared export]"
    assert report["raw_config_source_sha256"] == [hashlib.sha256(manifest["config_source"].encode()).hexdigest()]
    exported_row = json.loads((out / "matches.jsonl").read_text())
    for key in ("root_seed", "native_seed", "category", "outcome_a", "outcome_b",
                "simulated_seconds", "return_a", "steps", "trace", "stats_a"):
        assert exported_row[key] == row[key]
    csv_row = next(csv.DictReader(io.StringIO((out / "matches.csv").read_text())))
    assert json.loads(csv_row["stats_a"]) == row["stats_a"]
    assert csv_row["error"] == "[error text omitted from shared export]"


@pytest.mark.parametrize("crlf", [False, True])
def test_export_preserves_trace_body_and_replay(result_run, tmp_path, crlf):
    source, _, _, _ = result_run
    trace = source / "traces/m000000.ufctrace"
    if crlf:
        trace.write_bytes(trace.read_bytes().replace(b"\n", b"\r\n"))
    original = trace.read_bytes()
    out = tmp_path / "shared"
    export_results(source, out)
    exported = (out / "traces/m000000.ufctrace").read_bytes()
    separator = b"---\r\n" if crlf else b"---\n"
    assert original.split(separator, 1)[1] == exported.split(separator, 1)[1]
    assert trace.read_bytes() == original
    assert _core.replay_and_verify(str(out / "traces/m000000.ufctrace"))["verified"]
    metadata_line = next(line for line in exported.decode().splitlines() if line.startswith("metadata="))
    assert json.loads(metadata_line.partition("=")[2])["shared_export"]["metadata_sanitized"] is True


def test_export_does_not_follow_row_trace_references(result_run, tmp_path):
    source, _, _, row = result_run
    outside = tmp_path / "private.ufctrace"
    outside.write_bytes(b"DO NOT READ OR COPY")
    row["trace"] = "../../private.ufctrace"
    (source / "matches.jsonl").write_text(json.dumps(row) + "\n")
    out = tmp_path / "shared"
    report = export_results(source, out)
    assert json.loads((out / "matches.jsonl").read_text())["trace"] == "[external trace reference omitted]"
    assert "private.ufctrace" not in json.dumps(report)
    assert outside.read_bytes() == b"DO NOT READ OR COPY"


@pytest.mark.parametrize("destination", ["same", "child", "ancestor", "nonempty"])
def test_export_rejects_overlapping_or_nonempty_output(result_run, tmp_path, destination):
    source, _, _, _ = result_run
    before = _snapshot(source)
    out = {"same": source, "child": source / "shared", "ancestor": tmp_path,
           "nonempty": tmp_path / "existing"}[destination]
    if destination == "nonempty":
        out.mkdir()
        (out / "keep.txt").write_text("keep")
    with pytest.raises((ValueError, FileExistsError)):
        export_results(source, out)
    assert _snapshot(source) == before
    if destination == "nonempty":
        assert (out / "keep.txt").read_text() == "keep"


@pytest.mark.parametrize("target", ["manifest", "trace", "trace_directory", "destination"])
def test_export_rejects_symlinks_without_copying_targets(result_run, tmp_path, target):
    source, _, _, _ = result_run
    out = tmp_path / "shared"
    outside = tmp_path / "outside-private"
    outside.mkdir()
    secret = outside / "secret.json"
    secret.write_text('{"private": "must not be copied"}')
    try:
        if target == "manifest":
            (source / "manifest.json").unlink()
            (source / "manifest.json").symlink_to(secret)
        elif target == "trace":
            (source / "traces/m999999.ufctrace").symlink_to(secret)
        elif target == "trace_directory":
            (source / "traces/m000000.ufctrace").unlink()
            (source / "traces").rmdir()
            (source / "traces").symlink_to(outside, target_is_directory=True)
        else:
            out.symlink_to(outside, target_is_directory=True)
    except OSError:
        pytest.skip("Symbolic links are not available")
    with pytest.raises(ValueError):
        export_results(source, out)
    assert secret.read_text() == '{"private": "must not be copied"}'
    if target != "destination":
        assert not out.exists()


@pytest.mark.parametrize("corruption", ["trace_body", "trace_header", "metadata_json", "rows_json"])
def test_invalid_input_leaves_source_and_empty_output_unchanged(result_run, tmp_path, corruption):
    source, _, _, _ = result_run
    trace = source / "traces/m000000.ufctrace"
    if corruption == "trace_body":
        trace.write_bytes(trace.read_bytes() + b"/home/private/extra\n")
    elif corruption == "trace_header":
        trace.write_bytes(trace.read_bytes().replace(b"step_count=150", b"step_count=999999"))
    elif corruption == "metadata_json":
        (source / "manifest.json").write_text("malformed /home/private/config")
    else:
        (source / "matches.jsonl").write_text('{"unfinished": "/home/private')
    before = _snapshot(source)
    out = tmp_path / "empty"
    out.mkdir()
    with pytest.raises(ValueError) as error:
        export_results(source, out)
    assert "/home/private" not in str(error.value)
    assert _snapshot(source) == before
    assert list(out.iterdir()) == []
    assert not list(tmp_path.glob(".ufc-export-*"))


def test_unstructured_trace_metadata_is_omitted(result_run, tmp_path):
    source, _, _, _ = result_run
    trace = source / "traces/m000000.ufctrace"
    lines = trace.read_bytes().splitlines(keepends=True)
    trace.write_bytes(b"".join(b"metadata=raw private text /home/private/research\n"
                               if line.startswith(b"metadata=") else line for line in lines))
    out = tmp_path / "shared"
    report = export_results(source, out)
    assert report["redactions"]["unstructured_trace_metadata"] == 1
    assert b"raw private text" not in (out / "traces/m000000.ufctrace").read_bytes()
    assert _core.replay_and_verify(str(out / "traces/m000000.ufctrace"))["verified"]


def test_publish_failure_restores_empty_destination(result_run, tmp_path, monkeypatch):
    source, _, _, _ = result_run
    before = _snapshot(source)
    out = tmp_path / "empty"
    out.mkdir()

    def fail_publish(source, destination):
        raise PermissionError("private /home/user/output is unavailable")

    monkeypatch.setattr(sharing.os, "replace", fail_publish)
    with pytest.raises(ValueError) as error:
        export_results(source, out)
    assert "/home/user" not in str(error.value)
    assert _snapshot(source) == before
    assert out.is_dir() and list(out.iterdir()) == []
    assert not list(tmp_path.glob(".ufc-export-*"))
    assert "stage=publish, error=PermissionError" in str(error.value)


@pytest.mark.parametrize("build_id", [
    "GCC-14.2.1 20250110 (Red Hat 14.2.1-9)/Linux/unknown",
    "Clang-17.0.0 (clang-1700.0.13.3)/macOS/unknown",
    "MSVC-1944/Windows/v2.2.2.dev0",
])
def test_compiler_build_identifiers_are_not_absolute_paths(result_run, tmp_path, build_id):
    source, _, _, _ = result_run
    trace = source / "traces/m000000.ufctrace"
    original_lines = trace.read_bytes().splitlines(keepends=True)
    trace.write_bytes(b"".join(b"build_id=" + build_id.encode() + b"\n"
                               if line.startswith(b"build_id=") else line for line in original_lines))
    manifest = json.loads((source / "manifest.json").read_text())
    manifest["build_id"] = build_id
    _write_json(source / "manifest.json", manifest)
    out = tmp_path / "shared"
    export_results(source, out)
    assert json.loads((out / "manifest.json").read_text())["build_id"] == build_id
    exported_trace = out / "traces/m000000.ufctrace"
    assert b"build_id=" + build_id.encode() + b"\n" in exported_trace.read_bytes()
    assert _core.replay_and_verify(str(exported_trace))["verified"]


def test_real_absolute_path_in_trace_provenance_is_rejected(result_run, tmp_path):
    source, _, _, _ = result_run
    trace = source / "traces/m000000.ufctrace"
    lines = trace.read_bytes().splitlines(keepends=True)
    trace.write_bytes(b"".join(b"build_id=Clang (source=/home/private/build)/macOS/unknown\n"
                               if line.startswith(b"build_id=") else line for line in lines))
    out = tmp_path / "shared"
    with pytest.raises(ValueError) as error:
        export_results(source, out)
    assert "stage=trace_header" in str(error.value)
    assert "/home/private" not in str(error.value)
    assert not out.exists()
