import os
import sys
from pathlib import Path

os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from drive import GREY, RED, video_line  # noqa: E402


def test_not_connected():
    assert video_line(None, False) == ("Video: not connected", GREY)


def test_recording_shows_time_frames_and_drops():
    status = {"recording": True, "seconds": 102.4, "large_frames": 1020, "dropped": 0, "motors": True, "error": ""}
    assert video_line(status, True) == ("REC 01:42  1020 frames  0 dropped", RED)


def test_recording_without_motor_feed_says_so():
    status = {"recording": True, "seconds": 1, "large_frames": 3, "dropped": 0, "motors": False, "error": ""}
    assert video_line(status, True)[0].endswith("(no motor feed)")


def test_error_is_shown():
    status = {"recording": False, "error": "Can't write small/000001.jpg"}
    assert video_line(status, True) == ("Recording error: Can't write small/000001.jpg", RED)
