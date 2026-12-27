"""Turn a rover recording into a 3D room you can walk through.

    python3 mac/make_room.py <recording folder or recording name on the Pi>

Stages: copy, pick, colmap, brush, open. Each finished stage is skipped next
time, so a stopped run carries on where it stopped.
"""

from __future__ import annotations

import argparse
import csv
import queue
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from room_frames import pick_frames, read_large_frames, read_motors, sharpness  # noqa: E402
from room_steps import (  # noqa: E402
    brush_command,
    colmap_commands,
    count_registered_images,
    model_to_text_command,
    pick_largest_model,
    registration_problem,
    registration_warning,
    undistort_command,
    viewer_command,
)
from room_tools import MissingTools, Tools, check_python_packages, find_tools  # noqa: E402

PI_HOST = "indelible@raspberrypi.local"
STAGES = ["copy", "pick", "colmap", "brush", "open"]


class RoomError(Exception):
    """A failure explained in plain words."""


def subprocess_runner(argv: list[str], log: Path, quiet_seconds: float = 60) -> int:
    """Run a program, adding its output to the log and showing it in the terminal.

    A program that prints nothing for a while gets a "still running" line, so a
    long quiet stage (Brush trains silently) doesn't look stuck.
    """
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "a") as out:
        out.write("\n$ " + " ".join(argv) + "\n")
        out.flush()
        try:
            process = subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       text=True, errors="replace")
        except OSError as e:
            out.write(f"could not start: {e}\n")
            return 127
        assert process.stdout is not None
        lines: queue.Queue[str | None] = queue.Queue()

        def read() -> None:
            for line in process.stdout:
                lines.put(line)
            lines.put(None)

        threading.Thread(target=read, daemon=True).start()
        started = time.monotonic()
        while True:
            try:
                line = lines.get(timeout=quiet_seconds)
            except queue.Empty:
                minutes = int((time.monotonic() - started) // 60)
                print(f"      still running ({minutes} min so far)", flush=True)
                continue
            if line is None:
                break
            out.write(line)
            sys.stdout.write("    " + line)
            sys.stdout.flush()
        return process.wait()


def copy_command(name: str, dest: Path, host: str = PI_HOST) -> list[str]:
    return ["rsync", "-a", "--partial",
            "--include=large/***", "--include=frames.csv", "--include=motors.csv",
            "--include=camera.json", "--exclude=*",
            f"{host}:recordings/{name}/", str(dest) + "/"]


class Room:
    def __init__(self, folder: Path, run):
        self.folder = folder
        self.log = folder / "log.txt"
        self.run = run

    def marker(self, stage: str) -> Path:
        return self.folder / f".done-{stage}"

    def done(self, stage: str) -> bool:
        return self.marker(stage).exists()

    def start(self, stage: str) -> None:
        # Anything after an unfinished stage is out of date.
        for later in STAGES[STAGES.index(stage):]:
            self.marker(later).unlink(missing_ok=True)

    def finish(self, stage: str) -> None:
        self.marker(stage).write_text("")

    def program(self, argv: list[str], what: str) -> None:
        if self.run(argv, self.log) != 0:
            raise RoomError(f"{what} failed. The details are in {self.log}")


def _clear(*paths: Path) -> None:
    for path in paths:
        if path.is_dir():
            shutil.rmtree(path)
        elif path.exists():
            path.unlink()


def _stage(n: int, name: str, note: str = "") -> float:
    print(f"[{n}/5] {name}{note}", flush=True)
    return time.monotonic()


def _took(started: float) -> None:
    seconds = time.monotonic() - started
    print(f"      done in {int(seconds // 60)} min {int(seconds % 60)} s", flush=True)


def _copy(room: Room, name: str) -> Path:
    recording = room.folder / "recording"
    if room.done("copy"):
        _stage(1, "copy", " (already done)")
        return recording
    started = _stage(1, "copy", f" {name} from the Pi")
    room.start("copy")
    recording.mkdir(parents=True, exist_ok=True)
    if room.run(copy_command(name, recording), room.log) != 0 or not (recording / "frames.csv").exists():
        raise RoomError(f"Could not copy recording {name} from {PI_HOST}. Check the Pi is on "
                        f"and the name is right (ssh {PI_HOST} ls recordings).")
    room.finish("copy")
    _took(started)
    return recording


def _pick(room: Room, recording: Path) -> None:
    images = room.folder / "images"
    if room.done("pick"):
        _stage(2, "pick frames", " (already done)")
        return
    started = _stage(2, "pick frames")
    room.start("pick")
    _clear(images, room.folder / "picked.csv")
    if not (recording / "frames.csv").exists():
        raise RoomError(f"{recording} has no frames.csv: is it a rover recording?")
    frames = [f for f in read_large_frames(recording) if (recording / f.file).exists()]
    if not frames:
        raise RoomError(f"{recording} has no large frames to build a room from.")
    scores = {f.seq: sharpness(recording / f.file) for f in frames}
    frames = [f for f in frames if scores[f.seq] > 0]  # unreadable or blank pictures
    pick = pick_frames(frames, scores, read_motors(recording)) if frames else None
    if pick is None or not pick.frames:
        raise RoomError(f"{recording} has no usable frames: every picture was unreadable, "
                        "blank, or taken while spinning. Record again driving in curves.")
    if pick.warning:
        print(f"      Warning: {pick.warning}")
    images.mkdir(parents=True)
    with open(room.folder / "picked.csv", "w", newline="") as out:
        writer = csv.writer(out)
        writer.writerow(["seq", "sensor_ns", "file", "sharpness"])
        for f in pick.frames:
            shutil.copy2(recording / f.file, images / Path(f.file).name)
            writer.writerow([f.seq, f.ns, f.file, f"{scores[f.seq]:.1f}"])
    print(f"      picked {len(pick.frames)} of {len(frames)} frames")
    room.finish("pick")
    _took(started)


def _image_size(images: Path) -> tuple[int, int]:
    import cv2

    pictures = sorted(images.glob("*.jpg"))
    image = cv2.imread(str(pictures[0]), cv2.IMREAD_GRAYSCALE) if pictures else None
    if image is None:
        raise RoomError(f"Can't read the pictures in {images}. Run again with --fresh.")
    height, width = image.shape
    return width, height


def _colmap(room: Room, tools: Tools) -> Path:
    work = room.folder / "colmap"
    dataset = work / "undistorted"
    if room.done("colmap"):
        _stage(3, "colmap", " (already done)")
        return dataset
    started = _stage(3, "colmap", ": finding where each picture was taken (CPU, takes a while)")
    room.start("colmap")
    _clear(work)
    work.mkdir(parents=True)
    images = room.folder / "images"
    total = len(list(images.glob("*.jpg")))
    extract, match, mapper = colmap_commands(tools.colmap, images, work, *_image_size(images))
    room.program(extract, "COLMAP feature extraction")
    room.program(match, "COLMAP matching")
    (work / "sparse").mkdir()  # the mapper needs it to exist
    room.run(mapper, room.log)  # fails when it can place nothing; checked below

    counts: dict[str, int] = {}
    models = work / "sparse"
    for model in sorted(p for p in models.glob("*") if p.is_dir()) if models.exists() else []:
        text = work / "text" / model.name
        text.mkdir(parents=True, exist_ok=True)
        room.program(model_to_text_command(tools.colmap, model, text), "COLMAP model conversion")
        counts[model.name] = count_registered_images((text / "images.txt").read_text())
    if not counts:
        raise RoomError(registration_problem(0, total))
    best = pick_largest_model(counts)
    if len(counts) > 1:
        print(f"      COLMAP made {len(counts)} separate pieces; using the largest")
    print(f"      COLMAP placed {counts[best]} of {total} frames")
    problem = registration_problem(counts[best], total)
    if problem:
        raise RoomError(problem)
    warning = registration_warning(counts[best], total)
    if warning:
        print(f"      Warning: {warning}")
    room.program(undistort_command(tools.colmap, images, models / best, dataset),
                 "COLMAP undistortion")
    room.finish("colmap")
    _took(started)
    return dataset


def _brush(room: Room, tools: Tools, dataset: Path, steps: int, max_resolution: int) -> Path:
    splat = room.folder / "splat.ply"
    settings = f"steps={steps} max_resolution={max_resolution}"
    if room.done("brush") and splat.exists() and room.marker("brush").read_text() == settings:
        _stage(4, "brush", f" (already done, {steps} steps)")
        return splat
    started = _stage(4, "brush", f": training the room on the GPU ({steps} steps)")
    room.start("brush")
    _clear(splat)
    room.program(brush_command(tools.brush, dataset, room.folder, steps, max_resolution),
                 "Brush training")
    if not splat.exists():
        raise RoomError(f"Brush finished without writing {splat}. The details are in {room.log}")
    room.marker("brush").write_text(settings)
    _took(started)
    return splat


def run_room(recording: str, rooms: Path, tools: Tools, steps: int, max_resolution: int,
             open_viewer: bool, fresh: bool, run=subprocess_runner) -> Path:
    local = Path(recording).expanduser()
    if local.is_dir():
        name = local.resolve().name
    elif "/" not in recording and recording not in ("", ".", ".."):
        name, local = recording, None
    else:
        raise RoomError(f"There is no recording folder at {recording}")

    room = Room(rooms.expanduser() / name, run)
    if fresh and room.folder.exists():
        for item in room.folder.iterdir():
            if item.name not in ("recording", ".done-copy"):
                _clear(item)
    room.folder.mkdir(parents=True, exist_ok=True)
    with open(room.log, "a") as log:
        log.write(f"\n== make_room {recording} at {time.strftime('%Y-%m-%d %H:%M:%S')}\n")

    if local is None:
        local = _copy(room, name)
    else:
        _stage(1, "copy", " (recording is already on the Mac)")
    _pick(room, local)
    dataset = _colmap(room, tools)
    splat = _brush(room, tools, dataset, steps, max_resolution)
    if open_viewer:
        _stage(5, "open", ": WASD to move, right-drag to look, Q/E down and up")
        # How the window was closed decides the exit code; the room is made either way.
        room.run(viewer_command(tools.brush, splat), room.log)
    else:
        _stage(5, "open", " (skipped)")
    print(f"Room ready: {splat}")
    return splat


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Make a 3D room from a rover recording.")
    parser.add_argument("recording", help="a recording folder on the Mac, or a recording name on the Pi")
    parser.add_argument("--rooms", type=Path, default=Path.home() / "pathfinder-rooms")
    parser.add_argument("--steps", type=int, default=15000, help="Brush training steps")
    parser.add_argument("--max-resolution", type=int, default=1152,
                        help="largest image side Brush trains on")
    parser.add_argument("--no-open", action="store_true", help="don't open the viewer at the end")
    parser.add_argument("--fresh", action="store_true", help="start over (keeps the copied recording)")
    args = parser.parse_args(argv)
    try:
        check_python_packages()
        tools = find_tools()
        run_room(args.recording, args.rooms, tools, args.steps, args.max_resolution,
                 not args.no_open, args.fresh)
    except (RoomError, MissingTools) as e:
        print(f"\n{e}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\nStopped. Run the same command again to carry on.", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
