"""Checks a recording copied from the rover.

    scp -r indelible@raspberrypi.local:recordings/<folder> ~/pathfinder-recordings/
    python3 mac/check_recording.py ~/pathfinder-recordings/<folder>

Prints "OK: ..." for a clean recording, or the problems found (exit code 1).
"""
import csv
import sys
from pathlib import Path

MAX_GAP_NS = 50_000_000         # a small frame is due every 33.3 ms
MIN_LARGE_PER_SECOND = 9        # 10 are expected
MOTORS_EXPECTED_AFTER_S = 10    # a drive this long should have moved the wheels


def _rows(folder):
    with open(folder / "frames.csv", newline="") as file:
        return list(csv.DictReader(file))


def _motor_lines(folder):
    path = folder / "motors.csv"
    if not path.exists():
        return 0
    return max(0, len(path.read_text().splitlines()) - 1)


def summary(folder):
    rows = _rows(folder)
    small = [r for r in rows if r["stream"] == "small"]
    large = [r for r in rows if r["stream"] == "large"]
    times = [int(r["sensor_ns"]) for r in small]
    seconds = (times[-1] - times[0]) / 1e9 if len(times) > 1 else 0.0
    return small, large, seconds


def check(folder):
    """The problems found in the recording in `folder`; empty when it is clean."""
    folder = Path(folder)
    small, large, seconds = summary(folder)
    problems = []

    for before, after in zip(small, small[1:]):
        gap = int(after["sensor_ns"]) - int(before["sensor_ns"])
        if gap > MAX_GAP_NS:
            problems.append(f"gap of {gap / 1e6:.0f} ms before small frame {after['seq']}")

    if seconds > 0 and len(large) / seconds < MIN_LARGE_PER_SECOND:
        problems.append(f"only {len(large) / seconds:.1f} large frames a second (10 expected)")

    for row in small + large:
        if not (folder / row["file"]).exists():
            problems.append(f"missing file {row['file']}")

    if seconds > MOTORS_EXPECTED_AFTER_S and _motor_lines(folder) == 0:
        problems.append("no motor lines: was pathfinder-rover running?")

    return problems


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = Path(sys.argv[1]).expanduser()
    problems = check(folder)
    if problems:
        for problem in problems:
            print(problem)
        sys.exit(1)
    small, large, seconds = summary(folder)
    print(f"OK: {seconds:.1f} s, {len(small)} small, {len(large)} large frames, "
          f"{_motor_lines(folder)} motor lines")


if __name__ == "__main__":
    main()
