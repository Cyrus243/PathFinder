"""Find the programs the 3D room needs: COLMAP, Brush and OpenCV."""

from __future__ import annotations

import os
import shutil
from dataclasses import dataclass
from pathlib import Path

BRUSH_HOME = Path.home() / ".local/pathfinder/brush"

SETUP_LINE = "Run mac/setup_room_tools.sh once to install everything."


@dataclass(frozen=True)
class Tools:
    colmap: str
    brush: str


class MissingTools(Exception):
    """Raised when a tool is missing; the message says how to install it."""


def _executable(path: Path) -> bool:
    return path.is_file() and os.access(path, os.X_OK)


def _find_brush(path_env: str | None, brush_home: Path) -> str | None:
    env = os.environ.get("PATHFINDER_BRUSH")
    if env and _executable(Path(env)):
        return env
    home = brush_home / "brush_app"
    if _executable(home):
        return str(home)
    for name in ("brush_app", "brush"):
        found = shutil.which(name, path=path_env)
        if found:
            return found
    return None


def find_tools(path_env: str | None = None, brush_home: Path = BRUSH_HOME) -> Tools:
    colmap = shutil.which("colmap", path=path_env)
    brush = _find_brush(path_env, brush_home)
    missing = []
    if colmap is None:
        missing.append("COLMAP is not installed: brew install colmap")
    if brush is None:
        missing.append(f"Brush is not installed: it goes in {brush_home}")
    if missing:
        raise MissingTools("\n".join(missing + [SETUP_LINE]))
    return Tools(colmap=colmap, brush=brush)


def check_python_packages() -> None:
    try:
        import cv2  # noqa: F401
        import numpy  # noqa: F401
    except ImportError:
        raise MissingTools(
            "OpenCV is not installed: python3 -m pip install numpy opencv-python-headless\n"
            + SETUP_LINE
        ) from None
