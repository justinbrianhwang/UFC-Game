"""Exercise editable installation in a Unicode checkout with UTF-8 mode off."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdist-dir", type=Path, required=True)
    args = parser.parse_args()
    sources = list(args.sdist_dir.glob("*.tar.gz"))
    if len(sources) != 1:
        raise RuntimeError("Expected exactly one source distribution")
    with tempfile.TemporaryDirectory(prefix="ufc-editable-") as directory:
        root = Path(directory)
        source = root / "\uc5f0\uad6c \uacbd\ub85c"
        source.mkdir()
        with tarfile.open(sources[0]) as archive:
            # The archive was built by this workflow. Explicit filtering also
            # keeps this helper safe for a manually supplied source archive.
            archive.extractall(source, filter="data")
        project = next(path for path in source.iterdir() if path.is_dir())
        env_dir = root / "environment"
        subprocess.run([sys.executable, "-m", "venv", str(env_dir)], check=True)
        executable = env_dir / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        env = dict(os.environ, PYTHONUTF8="0", PYTHONIOENCODING="utf-8")
        env.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", "2")
        subprocess.run([str(executable), "-m", "pip", "install", "--upgrade", "pip"], check=True, env=env)
        subprocess.run([str(executable), "-m", "pip", "install", "-e", str(project)], check=True, env=env)
        check = r'''
import locale, pathlib, site, sys
import ufc_env
from ufc_env.core import MatchSession
from ufc_env.agents import ScriptedAgent, NativeAIAgent
assert sys.flags.utf8_mode == 0
pths = [p for d in site.getsitepackages() for p in pathlib.Path(d).glob('*ufc*.pth')]
assert pths, 'No editable .pth file found'
for p in pths:
    data = p.read_bytes()
    data.decode('ascii')
    data.decode('cp949')
    data.decode('cp1252')
assert pathlib.Path(ufc_env.__file__).resolve().is_relative_to(pathlib.Path(sys.argv[1]).resolve())
s = MatchSession(0, 1, agents=(ScriptedAgent(), NativeAIAgent('Easy')))
s.reset(seed=0)
s.step()
print('Unicode editable import and simulation passed with UTF-8 mode disabled')
print('Locale encoding:', locale.getencoding())
'''
        outside = root / "outside"
        outside.mkdir()
        subprocess.run([str(executable), "-c", check, str(project)], check=True, cwd=outside, env=env)


if __name__ == "__main__":
    main()
