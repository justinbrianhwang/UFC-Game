"""Build native tests and generate a fixture with this wheel's toolchain."""

from __future__ import annotations

import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, required=True)
    args = parser.parse_args()
    project = args.project.resolve()
    cmake_executable = shutil.which("cmake")
    if cmake_executable is None:
        if importlib.util.find_spec("cmake") is None:
            subprocess.run([sys.executable, "-m", "pip", "install", "cmake>=3.20"], check=True)
        cmake = [sys.executable, "-m", "cmake"]
    else:
        cmake = [cmake_executable]
    build = project / "build-sdk" / "ci-native"
    subprocess.run([
        *cmake, "-S", str(project), "-B", str(build),
        "-DCMAKE_BUILD_TYPE=Release", "-DUFC_BUILD_GAME=OFF",
        "-DUFC_BUILD_PYTHON=OFF", "-DUFC_BUILD_TOOLS=OFF", "-DUFC_BUILD_TESTS=ON",
    ], check=True)
    subprocess.run([
        *cmake, "--build", str(build), "--config", "Release", "--target", "logic_tests", "--parallel", "2",
    ], check=True)
    candidates = [build / "logic_tests", build / "Release" / "logic_tests.exe", build / "logic_tests.exe"]
    executable = next(path for path in candidates if path.is_file())
    env = dict(os.environ, UFC_WRITE_FIXTURE="1")
    subprocess.run([str(executable)], check=True, cwd=project, env=env)


if __name__ == "__main__":
    main()
