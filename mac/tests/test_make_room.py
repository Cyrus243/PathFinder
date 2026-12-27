import sys
from pathlib import Path

import cv2
import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from make_room import RoomError, copy_command, run_room  # noqa: E402
from room_tools import Tools  # noqa: E402

TOOLS = Tools(colmap="colmap", brush="brush_app")
NAME = "2026-12-27_05-23-29"


def make_recording(folder: Path, n: int = 40) -> Path:
    (folder / "large").mkdir(parents=True)
    board = (np.indices((130, 230)).sum(axis=0) // 10 % 2 * 255).astype(np.uint8)
    rows = ["seq,sensor_ns,stream,file"]
    for i in range(n):
        cv2.imwrite(str(folder / "large" / f"{i:06d}.jpg"), np.roll(board, i, axis=1))
        rows.append(f"{i},{i * 100_000_000},large,large/{i:06d}.jpg")
    (folder / "frames.csv").write_text("\n".join(rows) + "\n")
    (folder / "motors.csv").write_text("ns,left,right\n0,0.571,0.571\n")
    (folder / "camera.json").write_text("{}")
    return folder


def option(argv, name):
    return argv[argv.index(name) + 1]


class FakeRun:
    """Stands in for COLMAP, Brush and rsync, creating what each would write."""

    def __init__(self, placed=None, fail=None):
        self.calls = []
        self.placed = placed or {"0": 40}
        self.fail = dict(fail or {})  # program step -> times to fail

    def __call__(self, argv, log):
        assert all(isinstance(a, str) for a in argv)
        step = argv[1] if argv[0] == "colmap" else Path(argv[0]).name
        self.calls.append(step)
        log.parent.mkdir(parents=True, exist_ok=True)
        if self.fail.get(step):
            self.fail[step] -= 1
            if step == "brush_app":
                Path(option(argv, "--export-path"), "splat.ply").write_text("partial")
            return 1 if step != "rsync" else 23
        if step == "feature_extractor":
            Path(option(argv, "--database_path")).write_text("db")
        elif step == "mapper":
            out = Path(option(argv, "--output_path"))
            if not out.is_dir():
                return 1  # like COLMAP: "`output_path` is not a directory."
            for name in self.placed:
                (out / name).mkdir()
        elif step == "model_converter":
            name = Path(option(argv, "--input_path")).name
            out = Path(option(argv, "--output_path"))
            out.mkdir(parents=True, exist_ok=True)
            lines = []
            for i in range(self.placed[name]):
                lines += [f"{i} 1 0 0 0 0 0 0 1 {i:06d}.jpg", ""]
            (out / "images.txt").write_text("# header\n" + "\n".join(lines) + "\n")
        elif step == "image_undistorter":
            out = Path(option(argv, "--output_path"))
            (out / "images").mkdir(parents=True)
            (out / "sparse").mkdir()
        elif step == "brush_app" and "--export-path" in argv:
            Path(option(argv, "--export-path"), "splat.ply").write_text("splat")
        elif step == "rsync":
            make_recording(Path(argv[-1]))
        return 0


COLMAP_STEPS = ["feature_extractor", "sequential_matcher", "mapper", "model_converter",
                "image_undistorter"]


def make(recording, rooms, run, **kw):
    args = dict(tools=TOOLS, steps=100, max_resolution=640, open_viewer=True, fresh=False, run=run)
    args.update(kw)
    return run_room(str(recording), rooms, **args)


def test_full_run_produces_a_splat(tmp_path):
    rec = make_recording(tmp_path / NAME)
    run = FakeRun()
    splat = make(rec, tmp_path / "rooms", run)
    room = tmp_path / "rooms" / NAME
    assert splat == room / "splat.ply" and splat.read_text() == "splat"
    assert run.calls == COLMAP_STEPS + ["brush_app", "brush_app"]
    assert len(list((room / "images").glob("*.jpg"))) == 40
    assert (room / "picked.csv").exists()
    assert (room / "log.txt").exists()


def test_finished_stages_are_skipped(tmp_path):
    rec = make_recording(tmp_path / NAME)
    make(rec, tmp_path / "rooms", FakeRun())
    run = FakeRun()
    make(rec, tmp_path / "rooms", run)
    assert run.calls == ["brush_app"]  # only the viewer


def test_unfinished_stage_runs_again(tmp_path):
    rec = make_recording(tmp_path / NAME)
    run = FakeRun(fail={"brush_app": 1})
    with pytest.raises(RoomError):
        make(rec, tmp_path / "rooms", run)
    run.calls.clear()
    splat = make(rec, tmp_path / "rooms", run)
    assert run.calls == ["brush_app", "brush_app"]
    assert splat.read_text() == "splat"


def test_fresh_starts_over(tmp_path):
    rec = make_recording(tmp_path / NAME)
    make(rec, tmp_path / "rooms", FakeRun())
    run = FakeRun()
    make(rec, tmp_path / "rooms", run, fresh=True)
    assert run.calls == COLMAP_STEPS + ["brush_app", "brush_app"]


def test_paths_with_spaces(tmp_path):
    rec = make_recording(tmp_path / "my drives" / NAME)
    splat = make(rec, tmp_path / "My Rooms", FakeRun())
    assert splat == tmp_path / "My Rooms" / NAME / "splat.ply"


def test_recording_name_is_copied_from_the_pi(tmp_path):
    run = FakeRun()
    splat = make(NAME, tmp_path / "rooms", run)
    assert run.calls[0] == "rsync"
    assert (tmp_path / "rooms" / NAME / "recording" / "frames.csv").exists()
    assert splat.exists()


def test_copy_failure_is_a_plain_error(tmp_path):
    with pytest.raises(RoomError) as e:
        make(NAME, tmp_path / "rooms", FakeRun(fail={"rsync": 1}))
    assert NAME in str(e.value) and "raspberrypi.local" in str(e.value)


def test_missing_folder_is_a_plain_error(tmp_path):
    with pytest.raises(RoomError) as e:
        make(tmp_path / "nowhere" / NAME, tmp_path / "rooms", FakeRun())
    assert "nowhere" in str(e.value)


def test_too_few_placed_is_explained(tmp_path):
    rec = make_recording(tmp_path / NAME)
    with pytest.raises(RoomError) as e:
        make(rec, tmp_path / "rooms", FakeRun(placed={"0": 5}))
    assert "5 of 40" in str(e.value)


def test_split_model_uses_the_largest(tmp_path, capsys):
    rec = make_recording(tmp_path / NAME)
    run = FakeRun(placed={"0": 5, "1": 35})
    make(rec, tmp_path / "rooms", run)
    assert "2 separate pieces" in capsys.readouterr().out


def test_no_open_skips_the_viewer(tmp_path):
    rec = make_recording(tmp_path / NAME)
    run = FakeRun()
    make(rec, tmp_path / "rooms", run, open_viewer=False)
    assert run.calls == COLMAP_STEPS + ["brush_app"]


def test_copy_command(tmp_path):
    cmd = copy_command(NAME, tmp_path / "recording")
    assert cmd[0] == "rsync" and "--partial" in cmd
    for part in ("large/***", "frames.csv", "motors.csv", "camera.json"):
        assert f"--include={part}" in cmd
    assert cmd[-2] == f"indelible@raspberrypi.local:recordings/{NAME}/"
    assert cmd[-1] == str(tmp_path / "recording") + "/"


def test_quiet_program_shows_it_is_still_running(tmp_path, capsys):
    from make_room import subprocess_runner

    code = subprocess_runner([sys.executable, "-c", "import time; time.sleep(0.7)"],
                             tmp_path / "log.txt", quiet_seconds=0.2)
    assert code == 0
    assert "still running" in capsys.readouterr().out


def test_runner_logs_output_and_exit_code(tmp_path):
    from make_room import subprocess_runner

    log = tmp_path / "log.txt"
    code = subprocess_runner([sys.executable, "-c", "print('hello'); raise SystemExit(3)"], log)
    assert code == 3
    assert "hello" in log.read_text()


def test_spinning_only_drive_is_a_plain_error(tmp_path):
    rec = make_recording(tmp_path / NAME)
    (rec / "motors.csv").write_text("ns,left,right\n0,1.000,-1.000\n")
    for _ in range(2):  # the same plain message again on a rerun
        with pytest.raises(RoomError) as e:
            make(rec, tmp_path / "rooms", FakeRun())
        assert "no usable frames" in str(e.value)
    assert not (tmp_path / "rooms" / NAME / ".done-pick").exists()


def test_unreadable_picture_is_a_plain_error(tmp_path):
    rec = make_recording(tmp_path / NAME)
    for jpg in (rec / "large").glob("*.jpg"):
        jpg.write_bytes(b"not a jpeg")
    with pytest.raises(RoomError):
        make(rec, tmp_path / "rooms", FakeRun())


def test_changed_steps_train_again(tmp_path):
    rec = make_recording(tmp_path / NAME)
    make(rec, tmp_path / "rooms", FakeRun(), steps=100)
    run = FakeRun()
    make(rec, tmp_path / "rooms", run, steps=200)
    assert run.calls == ["brush_app", "brush_app"]  # training, then the viewer
    run = FakeRun()
    make(rec, tmp_path / "rooms", run, steps=200)
    assert run.calls == ["brush_app"]


def test_viewer_exit_code_is_not_an_error(tmp_path):
    rec = make_recording(tmp_path / NAME)
    make(rec, tmp_path / "rooms", FakeRun(), open_viewer=False)

    def viewer_quits_badly(argv, log):
        return 1

    splat = make(rec, tmp_path / "rooms", viewer_quits_badly)
    assert splat.exists()
