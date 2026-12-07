"""Sharing copies of evaluation runs: local paths removed, results and trace bodies preserved.

``export_run(run_dir, share_dir)`` reads a run directory (never modifying it) and writes a copy meant
for sharing. What it does, and what it does not do:

* Supported formats are rewritten: ``*.json``, ``*.jsonl``, ``*.csv``, ``*.md``, ``*.toml``, ``*.txt``
  and ``*.ufctrace``. In every string value (JSON is parsed, CSV cells holding JSON are parsed) local
  file-system paths are replaced: Windows drive paths (also with escaped backslashes), UNC paths,
  ``file:`` URIs, absolute POSIX paths with at least two components, and ``~/`` paths. A path inside
  the run directory becomes ``<run>/relative/path``; any other path becomes a consistent placeholder
  ``<local-path-N>`` (the same path always gets the same N within one export). Slashes in ordinary
  text (``W / D / L``, ``1/60``, URLs such as ``https://...``) are not treated as paths.
* Results, seeds, policy and checkpoint hashes, engine/build provenance, pair ids and gameplay ids
  are not touched, so ``summarize`` on the copy reproduces the same statistics.
* Traces: only the header lines (``label``, ``metadata`` and other text fields) are sanitised; every
  byte from the ``---`` separator to the end (commands and state hashes) is copied unchanged, and
  each exported trace is replay-verified.
* Not copied: model weights and other binary files, symbolic links (never followed), temporary
  files and files of any other format. Each is listed in ``export_report.json`` with the reason.
* ``export_report.json`` records the SHA-256 of every source and exported file and the number of
  replacements per category. The mapping from placeholders to original paths is not written.
* Limits: only the patterns above are recognised. Free text can still contain names, host names,
  e-mail addresses or other personal data; ``residual_warnings`` flags remaining occurrences of the
  current user's home directory or user name, but review the copy before publishing it.

A shared copy is for reading and auditing. It is not a re-runnable configuration: checkpoint paths
are placeholders (the checkpoint is identified by ``checkpoint_sha256`` in ``manifest.json``). To
re-run an experiment, use the original configuration file with the original checkpoint files.
"""
from __future__ import annotations

import csv
from datetime import datetime, timezone
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
from typing import Any

from . import _core
from .schema import SDK_VERSION

_SEP = r'(?:\\\\|\\|/)'                        # one separator, also an escaped backslash
_WIN = re.compile(r'(?<![A-Za-z0-9])[A-Za-z]:' + _SEP +
                  r'(?:[^\\/:*?"<>|\r\n\t]+?' + _SEP + r')*[^\\/:*?"<>|\r\n\t\s,;\'")\]}]*')
_UNC = re.compile(r'(?<![A-Za-z0-9:<>\\])(?:\\\\\\\\|\\\\)(?=[A-Za-z0-9._$-])[^\\/\s"\'<>|]+' + _SEP +
                  r'(?:[^\\/:*?"<>|\r\n\t]+?' + _SEP + r')*[^\\/:*?"<>|\r\n\t\s,;\'")\]}]*')
_URI = re.compile(r'\bfile:/{1,3}[^\s"\'<>]+', re.IGNORECASE)
# A path never starts right after a closing bracket: build ids such as
# "GCC-14.2.1 20250110 (Red Hat 14.2.1-11)/Linux/<commit>" are not paths.
_POSIX = re.compile(r'(?<![\w.~:/\\>)\]-])(?:~(?=/)|/(?=[^\s/]))(?:[^/\r\n\t"\'<>|]*?/)+[^/\s"\'<>|,;)\]}]*')
_PATTERNS = (('file_uri', _URI), ('windows', _WIN), ('unc', _UNC), ('posix', _POSIX))

TEXT_SUFFIXES = {'.md', '.toml', '.txt'}
WEIGHT_SUFFIXES = {'.zip', '.pt', '.pth', '.ckpt', '.safetensors', '.bin', '.onnx', '.pkl', '.pickle', '.npz', '.npy', '.h5'}
REPORT_NAME = 'export_report.json'


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class PathScrubber:
    """Replaces local paths in text with consistent placeholders."""

    def __init__(self, run_dir: Path):
        self.run_roots = []
        for root in {str(run_dir), str(run_dir.resolve()), os.path.abspath(run_dir)}:
            self.run_roots.append(self._norm(root).rstrip('/'))
        self.tokens: dict[str, str] = {}
        self.counts: dict[str, int] = {}

    @staticmethod
    def _norm(path: str) -> str:
        p = path.replace('\\\\', '\\').replace('\\', '/')
        if re.match(r'^[A-Za-z]:/', p) or p.startswith('//'):
            p = p.lower()                      # Windows paths are case-insensitive
        return p.rstrip('/') or p

    def _replace(self, kind: str, match: re.Match) -> str:
        raw = match.group(0)
        trailing = ''
        while raw and raw[-1] in '.:':          # sentence punctuation after a path
            trailing = raw[-1] + trailing; raw = raw[:-1]
        if kind == 'posix' and raw.count('/') < 2 and not raw.startswith('~'):
            return match.group(0)
        normalized = self._norm(raw)
        if kind == 'file_uri':
            from urllib.parse import unquote, urlparse
            parsed = urlparse(raw); normalized = self._norm(unquote(parsed.path).lstrip('/') if re.match(r'^/[A-Za-z]:', unquote(parsed.path)) else unquote(parsed.path))
        for root in self.run_roots:
            if normalized == root or normalized.startswith(root + '/'):
                self.counts['run_relative'] = self.counts.get('run_relative', 0) + 1
                rest = normalized[len(root):].lstrip('/')
                return ('<run>/' + rest if rest else '<run>') + trailing
        if normalized not in self.tokens:
            self.tokens[normalized] = f'<local-path-{len(self.tokens) + 1}>'
        self.counts[kind] = self.counts.get(kind, 0) + 1
        return self.tokens[normalized] + trailing

    def text(self, value: str) -> str:
        for kind, pattern in _PATTERNS:
            value = pattern.sub(lambda m, k=kind: self._replace(k, m), value)
        return value

    def json_value(self, value: Any) -> Any:
        if isinstance(value, str): return self.text(value)
        if isinstance(value, list): return [self.json_value(v) for v in value]
        if isinstance(value, dict): return {self.text(k): self.json_value(v) for k, v in value.items()}
        return value


def _dump_compact(value: Any) -> str:
    return json.dumps(value, ensure_ascii=True, allow_nan=False, sort_keys=True)


def _export_csv(data: str, scrub: PathScrubber) -> str:
    out = io.StringIO()
    writer = csv.writer(out, lineterminator='\r\n')
    for row in csv.reader(io.StringIO(data, newline='')):
        cells = []
        for cell in row:
            if cell[:1] in '{[':
                try:
                    cells.append(_dump_compact(scrub.json_value(json.loads(cell)))); continue
                except json.JSONDecodeError:
                    pass
            cells.append(scrub.text(cell))
        writer.writerow(cells)
    return out.getvalue()


def _export_trace(data: bytes, scrub: PathScrubber) -> tuple[bytes, str]:
    marker = b'\n---\n'
    split = data.find(marker)
    if not data.startswith(b'UFCTRACE ') or split < 0:
        raise ValueError('not a UFCTRACE file')
    header, body = data[:split + 1], data[split + 1:]          # body starts with '---\n'
    lines = []
    for line in header.decode('utf-8').split('\n')[:-1]:
        end = '\r' if line.endswith('\r') else ''
        line = line.rstrip('\r')
        key, sep, value = line.partition('=')
        if sep and key == 'metadata' and value:
            try: value = _dump_compact(scrub.json_value(json.loads(value)))
            except json.JSONDecodeError: value = scrub.text(value)
        elif sep:
            value = scrub.text(value)
        lines.append((key + sep + value if sep else line) + end)
    return ('\n'.join(lines) + '\n').encode('utf-8') + body, _sha256(body)


def export_run(source: str | Path, out: str | Path) -> dict:
    source = Path(source); out = Path(out)
    if not (source / 'manifest.json').is_file() and not (source / 'source_manifest.json').is_file():
        raise ValueError(f'{source} is not an evaluation run directory (no manifest.json)')
    src_abs, out_abs = source.resolve(), out.resolve()
    if out_abs == src_abs or src_abs in out_abs.parents or out_abs in src_abs.parents:
        raise ValueError('The export directory must be outside the run directory (and not contain it)')
    if out.exists() and any(out.iterdir()):
        raise FileExistsError('Choose a new, empty export directory')
    scrub = PathScrubber(source)
    files, excluded, traces = [], [], []
    candidates = []
    for root, dirs, names in os.walk(source, followlinks=False):
        root_path = Path(root)
        for d in sorted(dirs):
            if (root_path / d).is_symlink():
                excluded.append({'path': (root_path / d).relative_to(source).as_posix(), 'reason': 'symbolic link to a directory (not followed)'})
        dirs[:] = sorted(d for d in dirs if not (root_path / d).is_symlink())
        candidates.extend(root_path / n for n in sorted(names))
    for path in candidates:
        rel = path.relative_to(source).as_posix()
        suffix = path.suffix.lower()
        if path.is_symlink():
            excluded.append({'path': rel, 'reason': 'symbolic link (not followed)'}); continue
        if rel == REPORT_NAME:
            excluded.append({'path': rel, 'reason': 'previous export report'}); continue
        if suffix in WEIGHT_SUFFIXES:
            excluded.append({'path': rel, 'reason': 'model weights or binary data are not copied'}); continue
        if suffix == '.tmp':
            excluded.append({'path': rel, 'reason': 'temporary file'}); continue
        data = path.read_bytes()
        entry = {'path': rel, 'source_sha256': _sha256(data)}
        before = dict(scrub.counts)
        try:
            if suffix == '.json':
                value = json.loads(data.decode('utf-8'))
                exported = (json.dumps(scrub.json_value(value), indent=2, ensure_ascii=True, allow_nan=False) + '\n').encode('utf-8')
            elif suffix == '.jsonl':
                lines = [l for l in data.decode('utf-8').splitlines() if l.strip()]
                exported = ''.join(_dump_compact(scrub.json_value(json.loads(l))) + '\n' for l in lines).encode('utf-8')
            elif suffix == '.csv':
                exported = _export_csv(data.decode('utf-8'), scrub).encode('utf-8')
            elif suffix in TEXT_SUFFIXES:
                exported = scrub.text(data.decode('utf-8')).encode('utf-8')
            elif suffix == '.ufctrace':
                exported, body_hash = _export_trace(data, scrub)
                entry['body_sha256'] = body_hash
            else:
                excluded.append({'path': rel, 'reason': f'unsupported format ({suffix or "no extension"}); not copied'}); continue
        except (UnicodeDecodeError, ValueError) as exc:
            excluded.append({'path': rel, 'reason': f'could not be parsed as {suffix}: {type(exc).__name__}; not copied'}); continue
        target = out / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(exported)
        entry['exported_sha256'] = _sha256(exported)
        entry['action'] = 'copied unchanged' if exported == data else 'rewritten'
        entry['replacements'] = {k: scrub.counts.get(k, 0) - before.get(k, 0) for k in scrub.counts
                                 if scrub.counts.get(k, 0) != before.get(k, 0)}
        files.append(entry)
        if suffix == '.ufctrace':
            result = _core.replay_and_verify(str(target))
            exported_body = _export_trace(exported, PathScrubber(source))[1]
            traces.append({'path': rel, 'verified': bool(result['verified']) and result['steps'] == result['step_count'],
                           'steps': result['steps'], 'body_identical': exported_body == entry['body_sha256']})
    out.mkdir(parents=True, exist_ok=True)
    warnings = _residual_warnings(out)
    report = {
        'kind': 'ufc-eval export (sharing copy)', 'sdk_version': SDK_VERSION, 'engine_version': _core.ENGINE_VERSION,
        'created_at': datetime.now(timezone.utc).isoformat(), 'source_directory_name': source.name,
        'exported_files': len(files), 'excluded_files': len(excluded),
        'replacements': dict(sorted(scrub.counts.items())), 'distinct_local_paths_replaced': len(scrub.tokens),
        'traces_verified': f"{sum(t['verified'] and t['body_identical'] for t in traces)}/{len(traces)}",
        'files': files, 'excluded': excluded, 'traces': traces, 'residual_warnings': warnings,
        'scope': ('Paths recognised: Windows drive paths, UNC paths, file: URIs, absolute POSIX paths with two or more '
                  'components and ~/ paths, in JSON/JSONL/CSV/Markdown/TOML/text files and trace headers. Other '
                  'personal data in free text is not detected; review before publishing.'),
        'rerun_note': ('This copy is for reading and auditing. Checkpoint paths are placeholders; checkpoints are '
                       'identified by checkpoint_sha256. Re-run experiments from the original configuration.'),
    }
    report['ok'] = all(t['verified'] and t['body_identical'] for t in traces) and not warnings
    (out / REPORT_NAME).write_text(json.dumps(report, indent=2, ensure_ascii=True) + '\n', encoding='utf-8')
    return report


def _residual_warnings(out: Path) -> list[str]:
    """Flag remaining occurrences of this machine's home directory or user name (values not printed)."""
    needles = {}
    home = str(Path.home())
    for variant in {home, home.replace('\\', '/'), home.replace('\\', '\\\\')}:
        needles[variant.lower()] = 'home directory'
    for key in ('USERNAME', 'USER', 'LOGNAME'):
        name = os.environ.get(key)
        if name and len(name) >= 3:
            needles[name.lower()] = 'user name'
            needles[json.dumps(name, ensure_ascii=True)[1:-1].lower()] = 'user name (escaped)'
    found = []
    for path in sorted(out.rglob('*')):
        if not path.is_file(): continue
        text = path.read_bytes().decode('utf-8', errors='replace').lower()
        for needle, label in needles.items():
            if needle and needle in text:
                found.append(f'{path.relative_to(out).as_posix()}: contains the {label}')
    return sorted(set(found))
