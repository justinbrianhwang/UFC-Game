"""In-tree PEP 517 backend: scikit-build-core plus a locale-safe editable ``.pth``.

scikit-build-core writes the package search directory as a plain UTF-8 line into the editable
``_editable_skbc_<name>.pth``. CPython before 3.13 decodes ``.pth`` files with the locale encoding
(for example cp949 on Korean Windows when UTF-8 mode is off), so a checkout path with non-ASCII
characters makes ``site`` fail and the interpreter of that environment cannot start at all.

``build_editable`` therefore post-processes the editable wheel: every non-ASCII path line of that
``.pth`` is replaced by an ASCII ``import`` line that adds the same directory to ``sys.path`` (the
path is written as an escaped Python string literal, so it decodes identically under any locale).
ASCII lines are left untouched. The wheel's ``RECORD`` is rewritten with the new hash and size, so
pip records and uninstalls the file normally. Regular wheels and sdists are produced by
scikit-build-core unchanged.
"""
from __future__ import annotations

import base64
import hashlib
import os
from pathlib import Path
import zipfile

from scikit_build_core import build as _skbc

__all__ = [
    "build_editable", "build_sdist", "build_wheel", "get_requires_for_build_editable",
    "get_requires_for_build_sdist", "get_requires_for_build_wheel",
    "prepare_metadata_for_build_editable", "prepare_metadata_for_build_wheel",
]

get_requires_for_build_sdist = _skbc.get_requires_for_build_sdist
get_requires_for_build_wheel = _skbc.get_requires_for_build_wheel
get_requires_for_build_editable = _skbc.get_requires_for_build_editable
prepare_metadata_for_build_wheel = _skbc.prepare_metadata_for_build_wheel
prepare_metadata_for_build_editable = _skbc.prepare_metadata_for_build_editable
build_sdist = _skbc.build_sdist
build_wheel = _skbc.build_wheel

_PTH_PREFIX = "_editable_skbc_"


def locale_safe_pth(text: str) -> str:
    """Return ``.pth`` text whose every line is ASCII and that has the same effect.

    A plain path line is processed by ``site`` as: append the directory to ``sys.path`` if it exists
    and is not already there. The replacement ``import`` line does exactly that.
    """
    lines = []
    for line in text.splitlines():
        if line.isascii() or line.startswith(("import ", "import\t", "#")):
            lines.append(line)
            continue
        literal = ascii(line.rstrip())          # escaped, ASCII-only Python string literal
        lines.append("import os, sys; p = " + literal +
                     "; os.path.isdir(p) and p not in sys.path and sys.path.append(p)")
    result = "\n".join(lines) + "\n"
    if not result.isascii():                    # an import or comment line with non-ASCII text
        raise ValueError("editable .pth still contains non-ASCII text")
    return result


def _record_hash(data: bytes) -> str:
    digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode("ascii")
    return f"sha256={digest}"


def _rewrite_editable_wheel(path: Path) -> bool:
    with zipfile.ZipFile(path) as source:
        infos = source.infolist()
        contents = {info.filename: source.read(info.filename) for info in infos}
    pth_names = [n for n in contents if "/" not in n and n.startswith(_PTH_PREFIX) and n.endswith(".pth")]
    changed = {}
    for name in pth_names:
        original = contents[name]
        updated = locale_safe_pth(original.decode("utf-8")).encode("ascii")
        if updated != original:
            changed[name] = updated
    if not changed:
        return False
    record_name = next(n for n in contents if n.endswith(".dist-info/RECORD"))
    record_lines = []
    for line in contents[record_name].decode("utf-8").splitlines():
        name = line.split(",", 1)[0]
        if name in changed:
            line = f"{name},{_record_hash(changed[name])},{len(changed[name])}"
        record_lines.append(line)
    contents.update(changed)
    contents[record_name] = ("\n".join(record_lines) + "\n").encode("utf-8")
    temporary = path.with_name(path.name + ".tmp")
    with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED) as target:
        for info in infos:
            target.writestr(info, contents[info.filename])
    os.replace(temporary, path)
    return True


def build_editable(wheel_directory, config_settings=None, metadata_directory=None):
    name = _skbc.build_editable(wheel_directory, config_settings, metadata_directory)
    _rewrite_editable_wheel(Path(wheel_directory) / name)
    return name
