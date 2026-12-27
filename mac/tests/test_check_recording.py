import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from check_recording import check  # noqa: E402

FRAME_NS = 33_333_333


def make_recording(folder, seconds=2.0, gap_after=None, missing=None, motor_lines=1):
    """A fake recording: 30 small and 10 large frames a second."""
    (folder / "small").mkdir(parents=True)
    (folder / "large").mkdir()
    rows = ["seq,sensor_ns,stream,file"]
    ns = 0
    for seq in range(int(seconds * 30)):
        if gap_after is not None and seq == gap_after + 1:
            ns += 3 * FRAME_NS  # 100 ms instead of 33
        else:
            ns += FRAME_NS if seq else 0
        streams = ["small"] + (["large"] if seq % 3 == 0 else [])
        for stream in streams:
            name = f"{stream}/{seq:06d}.jpg"
            rows.append(f"{seq},{ns},{stream},{name}")
            if name != missing:
                (folder / name).write_bytes(b"\xff\xd8")
    (folder / "frames.csv").write_text("\n".join(rows) + "\n")
    motors = ["ns,left,right"] + [f"{i},0.500,0.500" for i in range(motor_lines)]
    (folder / "motors.csv").write_text("\n".join(motors) + "\n")
    return folder


def test_clean_recording_has_no_problems(tmp_path):
    assert check(make_recording(tmp_path / "r")) == []


def test_gap_is_reported_with_its_frame(tmp_path):
    problems = check(make_recording(tmp_path / "r", gap_after=10))
    assert len(problems) == 1
    assert "11" in problems[0]


def test_missing_file_is_reported_by_name(tmp_path):
    problems = check(make_recording(tmp_path / "r", missing="small/000005.jpg"))
    assert len(problems) == 1
    assert "small/000005.jpg" in problems[0]


def test_long_recording_without_motor_lines_is_reported(tmp_path):
    problems = check(make_recording(tmp_path / "r", seconds=11, motor_lines=0))
    assert len(problems) == 1
    assert "motor" in problems[0]


def test_too_few_large_frames_is_reported(tmp_path):
    folder = make_recording(tmp_path / "r")
    rows = (folder / "frames.csv").read_text().splitlines()
    (folder / "frames.csv").write_text("\n".join(r for r in rows if ",large," not in r) + "\n")
    problems = check(folder)
    assert len(problems) == 1
    assert "large" in problems[0]
