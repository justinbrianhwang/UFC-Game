"""Run cibuildwheel on the single source distribution produced by this run."""

import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdist-dir", type=Path, required=True)
    args = parser.parse_args()
    sources = list(args.sdist_dir.glob("*.tar.gz"))
    if len(sources) != 1:
        raise RuntimeError(f"Expected exactly one source distribution, found {len(sources)}")
    subprocess.run([sys.executable, "-m", "cibuildwheel", str(sources[0]), "--output-dir", "wheelhouse"], check=True)


if __name__ == "__main__":
    main()
