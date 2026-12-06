"""Export a derived evaluation copy without local absolute paths or model weights.

This handles the SDK's structured artifacts, not arbitrary secrets that user code
may put in free-form text. Raw configuration text and error messages are omitted.
"""
from __future__ import annotations

import csv
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import tempfile
from typing import Any

from . import _core


_JSON_FILES = ("manifest.json", "source_manifest.json", "correction.json", "summary.json")
_JSONL_FILES = ("matches.jsonl", "excluded_duplicates.jsonl")
_TRACE_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]*\.ufctrace\Z")
_TRACE_REFERENCE = re.compile(r"traces/[A-Za-z0-9][A-Za-z0-9_.-]*\.ufctrace\Z")
# A slash after a closing parenthesis can continue a relative identifier, such
# as Clang's compiler version followed by /macOS/ref; it does not start a path.
_ABSOLUTE_PATH = re.compile(
    r"(?i)(?:\bfile:[/\\]|(?<![\w])[a-z]:[/\\]|"
    r"(?<![:/\\])(?:\\\\|//)[^/\\\s]+[/\\]|(?<![\w:/\\)])/(?:[^\s]|$))"
)
_RAW_CONFIG_MARKER = "[raw configuration omitted; see sanitized config]"
_ERROR_MARKER = "[error text omitted from shared export]"


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _json_bytes(value: Any) -> bytes:
    return (json.dumps(value, ensure_ascii=True, allow_nan=False, indent=2) + "\n").encode("utf-8")


def _read_regular(path: Path) -> bytes:
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError("Export inputs must be regular files, not symbolic links")
    flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0)
    with os.fdopen(os.open(path, flags), "rb") as file:
        if not stat.S_ISREG(os.fstat(file.fileno()).st_mode):
            raise ValueError("Export inputs must be regular files")
        return file.read()


class _Sanitizer:
    def __init__(self):
        self.counts = {"absolute_path_strings": 0, "raw_configuration": 0,
                       "error_text": 0, "external_trace_references": 0,
                       "unstructured_trace_metadata": 0}
        self.config_hashes: list[str] = []

    def string(self, value: str) -> str:
        if _ABSOLUTE_PATH.search(value):
            self.counts["absolute_path_strings"] += 1
            return "[absolute-path-" + _sha256(value.encode("utf-8"))[:20] + "]"
        return value

    def value(self, value: Any, key: str = "") -> Any:
        field = key.lower()
        if field == "config_source" and isinstance(value, str):
            self.counts["raw_configuration"] += 1
            self.config_hashes.append(_sha256(value.encode("utf-8")))
            return _RAW_CONFIG_MARKER
        if (field in {"error", "errors", "traceback", "exception", "stderr", "stdout"}
                or field.endswith(("_error", "_errors", "_traceback"))):
            if isinstance(value, (str, list, dict)) and value:
                self.counts["error_text"] += 1
                return _ERROR_MARKER
        if field in {"trace", "trace_path"} and isinstance(value, str) and value:
            if not _TRACE_REFERENCE.fullmatch(value):
                self.counts["external_trace_references"] += 1
                return "[external trace reference omitted]"
        if isinstance(value, dict):
            result = {}
            for name, item in value.items():
                sanitized_name = self.string(name)
                if sanitized_name in result:
                    raise ValueError("Sanitized object keys are not unique")
                result[sanitized_name] = self.value(item, name)
            return result
        if isinstance(value, list):
            return [self.value(item) for item in value]
        if isinstance(value, str):
            # CSV nested objects and JSON encoded inside metadata need decoding
            # before matching paths, including JSON Unicode escape sequences.
            if value.lstrip().startswith(("{", "[")):
                try:
                    nested = json.loads(value)
                except (ValueError, TypeError):
                    pass
                else:
                    return json.dumps(self.value(nested), ensure_ascii=True, allow_nan=False)
            return self.string(value)
        return value


def _csv_bytes(data: bytes, sanitizer: _Sanitizer) -> bytes:
    reader = csv.DictReader(io.StringIO(data.decode("utf-8-sig"), newline=""))
    if reader.fieldnames is None or len(set(reader.fieldnames)) != len(reader.fieldnames):
        raise ValueError("Invalid evaluation CSV header")
    names = [sanitizer.string(name) for name in reader.fieldnames]
    if len(set(names)) != len(names):
        raise ValueError("Sanitized CSV headers are not unique")
    target = io.StringIO(newline="")
    writer = csv.DictWriter(target, fieldnames=names, lineterminator="\n")
    writer.writeheader()
    for row in reader:
        if None in row or any(value is None for value in row.values()):
            raise ValueError("Invalid evaluation CSV row")
        writer.writerow({new: sanitizer.value(row[old], old) for old, new in zip(reader.fieldnames, names)})
    return target.getvalue().encode("utf-8")


def _trace_bytes(data: bytes, sanitizer: _Sanitizer) -> bytes:
    lines = data.splitlines(keepends=True)
    if not lines or lines[0].rstrip(b"\r\n") != b"UFCTRACE 1":
        raise ValueError("Invalid trace format")
    fields = set()
    required = {"engine_version", "build_id", "fighter_a", "fighter_b", "rounds",
                "native_seed", "control_dt", "step_count", "label", "metadata"}
    for index in range(1, len(lines)):
        line = lines[index]
        body = line.rstrip(b"\r\n")
        if body == b"---":
            if fields != required:
                raise ValueError("Invalid trace header")
            return b"".join(lines)
        name, separator, raw = body.partition(b"=")
        key = name.decode("ascii")
        if not separator or key not in required or key in fields:
            raise ValueError("Invalid trace header")
        fields.add(key)
        if key in {"engine_version", "build_id"}:
            # These identify the original engine; do not silently rewrite them.
            if _ABSOLUTE_PATH.search(raw.decode("utf-8")):
                raise ValueError("Trace provenance contains a local path and cannot be preserved safely")
        elif key in {"label", "metadata"}:
            text = raw.decode("utf-8")
            if key == "label":
                replacement = sanitizer.string(text)
            else:
                try:
                    metadata = sanitizer.value(json.loads(text))
                except json.JSONDecodeError:
                    metadata = "[unstructured trace metadata omitted]"
                    sanitizer.counts["unstructured_trace_metadata"] += 1
                replacement = json.dumps({"source_metadata": metadata, "shared_export": {
                    "derived": True, "metadata_sanitized": True,
                    "source_metadata_sha256": _sha256(raw)}}, ensure_ascii=True, allow_nan=False)
            ending = line[len(body):]
            lines[index] = name + b"=" + replacement.encode("utf-8") + ending
    raise ValueError("Invalid trace header")


def export_results(source_dir: str | Path, out_dir: str | Path) -> dict:
    """Write a sanitized, derived copy to a new or empty directory.

    Only known result files and regular, directly contained traces are exported.
    Input paths, model files and archives are never followed or copied. Parsing
    errors leave the original run and the destination unchanged.
    """
    source = Path(source_dir)
    out = Path(out_dir)
    if source.is_symlink() or out.is_symlink():
        raise ValueError("Source and destination must not be symbolic links")
    source = source.resolve()
    out = out.resolve()
    if source == out or source in out.parents or out in source.parents:
        raise ValueError("Source and destination directories must not overlap")
    if not source.is_dir():
        raise ValueError("Source must be an evaluation directory")
    if out.exists() and (not out.is_dir() or any(out.iterdir())):
        raise FileExistsError("Choose a new or empty export directory")
    if not any((source / name).exists() for name in ("manifest.json", "source_manifest.json")):
        raise ValueError("Source does not contain an evaluation manifest")

    out.parent.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix=".ufc-export-", dir=out.parent))
    sanitizer = _Sanitizer()
    report = {"schema_version": 1, "kind": "sanitized_derived_export", "metadata_sanitized": True,
              "models_included": False, "simulation_rerun": False, "source_files": {}, "exported_files": {}}

    def read(name: str) -> bytes:
        data = _read_regular(source / name)
        report["source_files"][name] = {"sha256": _sha256(data), "bytes": len(data)}
        return data

    def write(name: str, data: bytes) -> None:
        target = staging / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        report["exported_files"][name] = {"sha256": _sha256(data), "bytes": len(data)}

    stage = "metadata"
    try:
        summary = None
        for name in _JSON_FILES:
            if not (source / name).exists() and not (source / name).is_symlink():
                continue
            data = read(name)
            value = sanitizer.value(json.loads(data))
            if not isinstance(value, dict):
                raise ValueError("Evaluation metadata must contain JSON objects")
            if name == "summary.json":
                summary = value
            else:
                value["shared_export"] = {"derived": True, "metadata_sanitized": True,
                                          "config_is_sanitized_reference": True,
                                          "source_file_sha256": _sha256(data)}
            write(name, _json_bytes(value))
        stage = "match_rows"
        for name in _JSONL_FILES:
            if not (source / name).exists() and not (source / name).is_symlink():
                continue
            rows = [sanitizer.value(json.loads(line)) for line in read(name).splitlines() if line.strip()]
            if not all(isinstance(row, dict) for row in rows):
                raise ValueError("Evaluation rows must contain JSON objects")
            write(name, b"".join((json.dumps(row, ensure_ascii=True, allow_nan=False) + "\n").encode("utf-8") for row in rows))
        stage = "match_csv"
        if (source / "matches.csv").exists() or (source / "matches.csv").is_symlink():
            write("matches.csv", _csv_bytes(read("matches.csv"), sanitizer))
        stage = "summary"
        if (source / "summary.md").exists() or (source / "summary.md").is_symlink():
            read("summary.md")  # Preserve its source hash, never its unstructured text.
        if summary is not None:
            write("summary.md", b"# Shared evaluation summary\n\nDerived metadata; original simulation results preserved.\n\n```json\n"
                  + _json_bytes(summary) + b"```\n")
        stage = "trace_directory"
        traces = source / "traces"
        if traces.is_symlink():
            raise ValueError("Trace directory must not be a symbolic link")
        if traces.exists():
            if not traces.is_dir():
                raise ValueError("Trace location must be a directory")
            for path in sorted(traces.iterdir()):
                if not _TRACE_NAME.fullmatch(path.name):
                    continue
                name = "traces/" + path.name
                stage = "trace_header"
                data = _trace_bytes(read(name), sanitizer)
                write(name, data)
                # The native parser checks counts, commands and hash syntax without
                # replaying the fight or changing any command/hash bytes.
                stage = "trace_validation"
                _core.TracePlayer(str(staging / name))
        stage = "export_report"
        report["redactions"] = sanitizer.counts
        report["raw_config_source_sha256"] = sorted(set(sanitizer.config_hashes))
        report["notes"] = ["Original engine and run provenance are retained; this export did not rerun matches.",
                           "Configuration paths are placeholders, so the exported configuration is not directly runnable.",
                           "Raw configuration text, error messages, archives, weights and unknown files are omitted.",
                           "Absolute-path sanitization is not a detector for every secret in arbitrary user-authored text."]
        (staging / "export_report.json").write_bytes(_json_bytes(report))
        stage = "publish"
        removed_empty_destination = out.exists()
        if removed_empty_destination:
            out.rmdir()  # Only an empty destination can be replaced.
        try:
            os.replace(staging, out)
        except OSError:
            if removed_empty_destination and not out.exists():
                out.mkdir()
            raise
        return report
    except (OSError, ValueError, TypeError, UnicodeError, RuntimeError) as exc:
        # The stage and exception class help diagnose failures without exposing
        # the original exception message, which may contain private paths.
        raise ValueError("Unable to export results safely; input and destination were not modified "
                         f"(stage={stage}, error={type(exc).__name__})") from None
    finally:
        if staging.exists():
            shutil.rmtree(staging)
