"""Pick the sharp, useful large frames of a rover recording for the 3D room."""

from __future__ import annotations

import bisect
import csv
import statistics
from dataclasses import dataclass
from pathlib import Path

SHARPNESS_WIDTH = 576
BLUR_FRACTION = 0.3


@dataclass(frozen=True)
class Frame:
    seq: int
    ns: int
    file: str  # relative to the recording, e.g. large/000123.jpg


@dataclass(frozen=True)
class Pick:
    frames: list[Frame]
    warning: str | None


def read_large_frames(recording: Path) -> list[Frame]:
    with open(recording / "frames.csv", newline="") as f:
        rows = [r for r in csv.DictReader(f) if r["stream"] == "large"]
    found = [Frame(int(r["seq"]), int(r["sensor_ns"]), r["file"]) for r in rows]
    return sorted(found, key=lambda fr: fr.ns)


def read_motors(recording: Path) -> list[tuple[int, float, float]]:
    path = recording / "motors.csv"
    if not path.exists():
        return []
    with open(path, newline="") as f:
        reader = csv.reader(f)
        next(reader, None)
        lines = []
        for row in reader:
            try:
                lines.append((int(row[0]), float(row[1]), float(row[2])))
            except (ValueError, IndexError):
                continue  # e.g. a last line cut off when the power went
    return sorted(lines)


def sharpness(path: Path) -> float:
    import cv2

    image = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
    if image is None:
        return 0.0
    height, width = image.shape
    small = cv2.resize(image, (SHARPNESS_WIDTH, max(1, round(height * SHARPNESS_WIDTH / width))),
                       interpolation=cv2.INTER_AREA)
    return float(cv2.Laplacian(small, cv2.CV_64F).var())


def is_spinning(left: float, right: float) -> bool:
    if left * right >= 0:
        return False
    return abs(abs(left) - abs(right)) <= 0.25 * max(abs(left), abs(right))


def _speed_at(motors: list[tuple[int, float, float]], times: list[int], ns: int):
    i = bisect.bisect_right(times, ns) - 1
    return None if i < 0 else (motors[i][1], motors[i][2])


def pick_frames(
    frames: list[Frame],
    scores: dict[int, float],
    motors: list[tuple[int, float, float]],
    target: int = 250,
    minimum: int = 150,
    maximum: int = 300,
) -> Pick:
    times = [m[0] for m in motors]
    speeds = [_speed_at(motors, times, f.ns) for f in frames]

    moving = [(f, s) for f, s in zip(frames, speeds) if s is None or not is_spinning(*s)]

    if moving:
        median = statistics.median(scores[f.seq] for f, _ in moving)
        moving = [(f, s) for f, s in moving if scores[f.seq] >= BLUR_FRACTION * median]

    # Each stop keeps only its sharpest frame.
    kept: list[Frame] = []
    stop: list[Frame] = []
    for f, s in moving:
        if s == (0.0, 0.0):
            stop.append(f)
            continue
        if stop:
            kept.append(max(stop, key=lambda fr: scores[fr.seq]))
            stop = []
        kept.append(f)
    if stop:
        kept.append(max(stop, key=lambda fr: scores[fr.seq]))

    count = min(max(minimum, min(target, maximum)), len(kept))
    if count >= len(kept):
        picked = kept
    else:
        first, last = kept[0].ns, kept[-1].ns
        width = (last - first) / count
        best: dict[int, Frame] = {}
        for f in kept:
            window = min(count - 1, int((f.ns - first) / width))
            if window not in best or scores[f.seq] > scores[best[window].seq]:
                best[window] = f
        picked = [best[w] for w in sorted(best)]

    warning = None
    if len(picked) < minimum:
        warning = (f"Only {len(picked)} usable frames (150 or more is better): "
                   "record for longer, in curves, without spinning.")
    return Pick(frames=picked, warning=warning)
