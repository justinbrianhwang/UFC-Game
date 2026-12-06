"""Keep editable install paths readable by Python's pre-3.13 locale decoder.

scikit-build-core writes UTF-8 .pth files, whereas Python 3.11/3.12 read them
using the system locale. On Windows a non-ASCII checkout can therefore be
unimportable. This hook changes the generated editable wheel only; it does not
patch Python, site.py, or the installed build backend.
"""

from __future__ import annotations

import base64
import csv
import hashlib
import io
import ntpath
import os
from pathlib import Path
import posixpath
import tempfile
import zipfile


def ascii_pth(data: bytes) -> bytes:
    """Preserve .pth behavior with ASCII source and escaped Unicode strings."""
    if data.isascii():
        return data
    lines = []
    for line in data.decode("utf-8").splitlines():
        if line.isascii():
            lines.append(line)
        elif line.startswith("#"):
            lines.append(line.encode("ascii", "backslashreplace").decode("ascii"))
        elif line.startswith(("import ", "import\t")):
            lines.append(f"import builtins; builtins.exec({ascii(line)})")
        else:
            path = line.rstrip()
            # scikit-build-core emits absolute source paths. Fail explicitly if
            # a future backend changes this contract rather than resolve a path
            # against the build directory instead of the installed site-packages.
            if not (posixpath.isabs(path) or ntpath.isabs(path)):
                raise ValueError("Expected an absolute editable source path")
            literal = ascii(path)
            lines.append(
                "import os, sys; "
                f"sys.path.append({literal}) if os.path.exists({literal}) "
                f"and {literal} not in sys.path else None"
            )
    return ("\n".join(lines) + "\n").encode("ascii")


def rewrite_editable_wheel(wheel: Path) -> bool:
    """Rewrite non-ASCII .pth members and their RECORD hashes atomically."""
    with zipfile.ZipFile(wheel) as archive:
        entries = [(info, archive.read(info.filename)) for info in archive.infolist()]
    rewritten = [
        (info, ascii_pth(data) if info.filename.endswith(".pth") else data)
        for info, data in entries
    ]
    if all(before == after for (_, before), (_, after) in zip(entries, rewritten)):
        return False
    records = [info.filename for info, _ in entries if info.filename.endswith(".dist-info/RECORD")]
    if len(records) != 1:
        raise ValueError("An editable wheel must contain exactly one RECORD")
    record = records[0]
    if any(info.filename in (record + ".jws", record + ".p7s") for info, _ in entries):
        raise ValueError("Refusing to modify a signed editable wheel")
    buffer = io.StringIO(newline="")
    writer = csv.writer(buffer, lineterminator="\n")
    for info, data in rewritten:
        if info.filename == record:
            continue
        digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode("ascii")
        writer.writerow([info.filename, "sha256=" + digest, str(len(data))])
    writer.writerow([record, "", ""])
    record_data = buffer.getvalue().encode("utf-8")
    descriptor, temporary_name = tempfile.mkstemp(prefix=wheel.stem + "-", suffix=".whl", dir=wheel.parent)
    os.close(descriptor)
    temporary = Path(temporary_name)
    try:
        with zipfile.ZipFile(temporary, "w") as archive:
            for info, data in rewritten:
                archive.writestr(info, record_data if info.filename == record else data)
        os.replace(temporary, wheel)
    finally:
        temporary.unlink(missing_ok=True)
    return True
