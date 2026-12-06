"""Regression tests for locale-independent editable wheel metadata."""

import base64
import csv
import hashlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import sys
import zipfile

import pytest


_helper = Path(__file__).resolve().parents[2] / "_build_backend" / "_editable.py"
if not _helper.exists():
    pytest.skip("Packaging tests require the source distribution backend", allow_module_level=True)
_spec = importlib.util.spec_from_file_location("ufc_editable_test_helper", _helper)
_editable = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_editable)


def test_unicode_pth_imports_with_legacy_locale(tmp_path):
    source = tmp_path / "\uc5f0\uad6c \uacbd\ub85c"
    source.mkdir()
    (source / "editable_probe.py").write_text("VALUE = 42\n", encoding="ascii")
    target = tmp_path / "site-packages"
    target.mkdir()
    transformed = _editable.ascii_pth((str(source) + "\n").encode("utf-8"))
    assert transformed.decode("ascii") == transformed.decode("cp949") == transformed.decode("cp1252")
    (target / "probe.pth").write_bytes(transformed)
    subprocess.run([
        sys.executable, "-c",
        "import site,sys; site.addsitedir(sys.argv[1]); import editable_probe; assert editable_probe.VALUE == 42",
        str(target),
    ], check=True, cwd=tmp_path, env=dict(os.environ, PYTHONUTF8="0"))


def test_unicode_import_statement_keeps_semantics(tmp_path):
    target = tmp_path / "site-packages"
    target.mkdir()
    value = "\uc120\uc218"
    (target / "probe.pth").write_bytes(_editable.ascii_pth(
        f"import builtins; builtins.ufc_packaging_probe = {value!r}\n".encode("utf-8")
    ))
    subprocess.run([
        sys.executable, "-c",
        "import site,sys,builtins; site.addsitedir(sys.argv[1]); assert builtins.ufc_packaging_probe == sys.argv[2]",
        str(target), value,
    ], check=True, cwd=tmp_path)


def test_editable_wheel_record_and_idempotence(tmp_path):
    wheel = tmp_path / "ufc_env-0.0.0-py3-none-any.whl"
    record = "ufc_env-0.0.0.dist-info/RECORD"
    original_path = str(tmp_path / "\uc120\uc218") + "\n"
    with zipfile.ZipFile(wheel, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("_ufc_env_editable.pth", original_path.encode("utf-8"))
        archive.writestr("_ufc_env_editable.py", b"# existing backend loader\n")
        archive.writestr(record, b"")
    assert _editable.rewrite_editable_wheel(wheel)
    with zipfile.ZipFile(wheel) as archive:
        assert archive.read("_ufc_env_editable.pth").isascii()
        rows = list(csv.reader(io.StringIO(archive.read(record).decode("utf-8"))))
        assert {row[0] for row in rows} == set(archive.namelist())
        for name, digest, size in rows:
            if name == record:
                assert digest == size == ""
                continue
            data = archive.read(name)
            expected = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode("ascii")
            assert digest == "sha256=" + expected
            assert int(size) == len(data)
    before = wheel.read_bytes()
    assert not _editable.rewrite_editable_wheel(wheel)
    assert wheel.read_bytes() == before


def test_ascii_pth_is_unchanged_and_relative_unicode_path_fails():
    data = b"import loader\n/checkout/python\n"
    assert _editable.ascii_pth(data) == data
    with pytest.raises(ValueError, match="absolute"):
        _editable.ascii_pth("relative/\uc120\uc218\n".encode("utf-8"))
