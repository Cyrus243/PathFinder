import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from room_tools import MissingTools, find_tools  # noqa: E402


def make_exe(path: Path) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!/bin/sh\n")
    path.chmod(0o755)
    return path


@pytest.fixture(autouse=True)
def no_brush_env(monkeypatch):
    monkeypatch.delenv("PATHFINDER_BRUSH", raising=False)


def test_finds_tools_on_path(tmp_path):
    colmap = make_exe(tmp_path / "bin" / "colmap")
    brush = make_exe(tmp_path / "bin" / "brush_app")
    tools = find_tools(path_env=str(tmp_path / "bin"), brush_home=tmp_path / "none")
    assert tools.colmap == str(colmap)
    assert tools.brush == str(brush)


def test_missing_tools_named_with_install_lines(tmp_path):
    (tmp_path / "empty").mkdir()
    with pytest.raises(MissingTools) as e:
        find_tools(path_env=str(tmp_path / "empty"), brush_home=tmp_path / "none")
    assert "brew install colmap" in str(e.value)
    assert "mac/setup_room_tools.sh" in str(e.value)


def test_brush_home_is_used(tmp_path):
    make_exe(tmp_path / "bin" / "colmap")
    brush = make_exe(tmp_path / "home" / "brush_app")
    tools = find_tools(path_env=str(tmp_path / "bin"), brush_home=tmp_path / "home")
    assert tools.brush == str(brush)


def test_brush_env_variable_wins(tmp_path, monkeypatch):
    make_exe(tmp_path / "bin" / "colmap")
    make_exe(tmp_path / "home" / "brush_app")
    mine = make_exe(tmp_path / "elsewhere" / "brush")
    monkeypatch.setenv("PATHFINDER_BRUSH", str(mine))
    tools = find_tools(path_env=str(tmp_path / "bin"), brush_home=tmp_path / "home")
    assert tools.brush == str(mine)
