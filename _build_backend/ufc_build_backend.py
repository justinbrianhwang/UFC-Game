"""Delegate builds to scikit-build-core, fixing only legacy editable .pth files."""

from pathlib import Path

# Re-export all supported PEP 517 hooks, including conditional metadata hooks.
from scikit_build_core.build import *  # noqa: F401,F403
from scikit_build_core.build import build_editable as _build_editable

from _editable import rewrite_editable_wheel


def build_editable(wheel_directory, config_settings=None, metadata_directory=None):
    filename = _build_editable(wheel_directory, config_settings, metadata_directory)
    rewrite_editable_wheel(Path(wheel_directory) / filename)
    return filename
