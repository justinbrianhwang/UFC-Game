"""Run tests from an unrelated directory against the installed release wheel."""

from __future__ import annotations

import argparse
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, required=True)
    args = parser.parse_args()
    project = args.project.resolve()
    import ufc_env

    installed = Path(ufc_env.__file__).resolve()
    if installed.is_relative_to(project):
        raise RuntimeError(f"Tests imported the source checkout instead of the installed wheel: {installed}")
    print(f"Installed wheel: Python {platform.python_version()}, {platform.platform()}, {installed}", flush=True)
    with tempfile.TemporaryDirectory(prefix="ufc-wheel-tests-") as directory:
        target = Path(directory)
        for relative in ("python/tests", "examples", "_build_backend"):
            source = project / relative
            if source.is_dir():
                shutil.copytree(source, target / relative, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
        subprocess.run([
            sys.executable, "-m", "pytest", "python/tests", "-m", "not train", "-W", "error",
            "--basetemp", str(target / "pytest-temp"),
        ], check=True, cwd=target)


if __name__ == "__main__":
    main()
