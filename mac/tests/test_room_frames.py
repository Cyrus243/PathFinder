import sys
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from room_frames import (  # noqa: E402
    Frame,
    is_spinning,
    pick_frames,
    read_large_frames,
    read_motors,
    sharpness,
)

MS = 1_000_000
STEP = 100 * MS  # large frames come about 10 a second


def frames(n, start=0):
    return [Frame(seq=i, ns=start + i * STEP, file=f"large/{i:06d}.jpg") for i in range(n)]


def even_scores(fs, value=100.0):
    return {f.seq: value for f in fs}


def test_spinning_frames_are_dropped():
    fs = frames(300)
    motors = [(0, 0.6, 0.6), (10 * STEP, 1.0, -1.0), (20 * STEP, 0.6, 0.6)]
    picked = pick_frames(fs, even_scores(fs), motors).frames
    assert not any(10 <= f.seq <= 19 for f in picked)


def test_turning_in_a_curve_is_kept():
    assert not is_spinning(0.98, 0.26)
    assert is_spinning(1.0, -1.0)
    assert is_spinning(-0.6, 0.55)
    assert not is_spinning(0.0, 0.0)


def test_standing_still_keeps_one_frame_per_stop():
    fs = frames(300)
    motors = [(0, 0.6, 0.6), (100 * STEP, 0.0, 0.0), (140 * STEP, 0.6, 0.6)]
    picked = pick_frames(fs, even_scores(fs), motors).frames
    assert sum(1 for f in picked if 100 <= f.seq <= 139) <= 1


def test_blurred_frames_are_dropped():
    fs = frames(300)
    scores = even_scores(fs)
    scores[50] = 10.0
    picked = pick_frames(fs, scores, [(0, 0.6, 0.6)]).frames
    assert all(f.seq != 50 for f in picked)


def test_picks_are_spread_over_the_drive():
    fs = frames(3000)
    rng = np.random.default_rng(1)
    scores = {f.seq: float(rng.uniform(80, 120)) for f in fs}
    picked = pick_frames(fs, scores, [(0, 0.6, 0.6)], target=250).frames
    assert len(picked) == 250
    duration = fs[-1].ns - fs[0].ns
    gaps = [b.ns - a.ns for a, b in zip(picked, picked[1:])]
    assert max(gaps) <= 3 * duration / 250
    assert [f.seq for f in picked] == sorted(f.seq for f in picked)


def test_long_stops_do_not_waste_picks():
    # 300 moving frames, then a 60 s stop, then 300 moving frames.
    fs = frames(300) + frames(300, start=900 * STEP)
    fs = [Frame(i, f.ns, f.file) for i, f in enumerate(fs)]
    motors = [(0, 0.6, 0.6), (300 * STEP, 0.0, 0.0), (900 * STEP, 0.6, 0.6)]
    pick = pick_frames(fs, even_scores(fs), motors, target=250)
    assert len(pick.frames) == 250


def test_few_frames_are_all_used_with_a_warning():
    fs = frames(80)
    pick = pick_frames(fs, even_scores(fs), [(0, 0.6, 0.6)])
    assert len(pick.frames) == 80
    assert pick.warning is not None and "80" in pick.warning


def test_enough_frames_give_no_warning():
    fs = frames(600)
    assert pick_frames(fs, even_scores(fs), [(0, 0.6, 0.6)]).warning is None


def test_no_motor_lines_keeps_motion_unfiltered():
    fs = frames(120)
    pick = pick_frames(fs, even_scores(fs), [])
    assert len(pick.frames) == 120


def test_frames_before_the_first_motor_line_are_unfiltered():
    fs = frames(120)
    pick = pick_frames(fs, even_scores(fs), [(60 * STEP, 0.0, 0.0)])
    assert sum(1 for f in pick.frames if f.seq < 60) == 60


def test_sharpness_prefers_a_sharp_image(tmp_path):
    board = (np.indices((432, 768)).sum(axis=0) // 24 % 2 * 255).astype(np.uint8)
    sharp = tmp_path / "sharp.jpg"
    blurred = tmp_path / "blurred.jpg"
    cv2.imwrite(str(sharp), board)
    cv2.imwrite(str(blurred), cv2.GaussianBlur(board, (0, 0), 6))
    assert sharpness(sharp) > sharpness(blurred)


def test_reads_a_recording(tmp_path):
    (tmp_path / "frames.csv").write_text(
        "seq,sensor_ns,stream,file\n"
        "3,300,large,large/000003.jpg\n"
        "3,300,small,small/000003.jpg\n"
        "4,400,small,small/000004.jpg\n"
        "6,600,large,large/000006.jpg\n"
    )
    (tmp_path / "motors.csv").write_text("ns,left,right\n250,0.571,0.571\n500,1.000,-1.000\n")
    assert read_large_frames(tmp_path) == [
        Frame(3, 300, "large/000003.jpg"),
        Frame(6, 600, "large/000006.jpg"),
    ]
    assert read_motors(tmp_path) == [(250, 0.571, 0.571), (500, 1.0, -1.0)]


def test_missing_or_empty_motors_file(tmp_path):
    assert read_motors(tmp_path) == []
    (tmp_path / "motors.csv").write_text("ns,left,right\n")
    assert read_motors(tmp_path) == []


def test_cut_off_motor_line_is_skipped(tmp_path):
    (tmp_path / "motors.csv").write_text("ns,left,right\n250,0.571,0.571\n500,1.0,-\n")
    assert read_motors(tmp_path) == [(250, 0.571, 0.571)]
