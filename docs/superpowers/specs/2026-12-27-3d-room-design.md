# Step 3: The 3D Room on the Mac — Design

## Intent

The owner wants to walk around a room in 3D on their Mac, like in a 3D game:
move with the keyboard, look with the mouse, and have it look like the real
room. The room comes from a recording the rover made in step 2. Success is that
it feels like being there.

This is step 3 of HANDOFF.md ("One command: copy the recording, pick 150 to 300
sharp frames, run COLMAP, then Brush"). Step 4 (live SLAM) and step 5 (real
scale, self-driving) come later and don't depend on this step's output format.

## Goals

- **One command** on the Mac turns a rover recording into a 3D room and opens it
  for walking around.
- **Photo-like look.** The room is a Gaussian splat (millions of small coloured
  blobs made from the photos), not a grey or textured polygon mesh.
- **Game-style walking.** First-person: WASD (or arrows) to move, the mouse to
  look, inside the room.
- **Uses the Mac's GPU** (owner's request). Brush trains on the GPU through
  Metal.
- **Runs on the owner's Mac:** Apple M2, 8 GB memory, no NVIDIA GPU.

## Non-goals

- Real measurements or true size. One camera gives shape, not scale (step 5).
- Building the room live while driving (step 4 is SLAM, not this).
- Sharing the room on the web, or a phone viewer.
- A polygon mesh for games or 3D printing.
- Perfect quality on the first version: blurry or patchy spots are acceptable,
  especially where the rover never looked.

## Anti-goals (a failure even if it technically works)

- A room you can only spin from the outside, like a toy in a box, instead of
  walking through it.
- A pipeline that needs the owner to type a series of COLMAP or Brush commands,
  or edit config files.
- A run that makes the Mac unusable for hours: an 8 GB machine that swaps itself
  to a halt.

## Constraints

- **Input:** a step 2 recording folder (layout in rover/README.md and
  protocol.md): `large/<seq>.jpg` (2304x1296, about 10 a second), `small/`,
  `frames.csv` (`seq,sensor_ns,stream,file`), `motors.csv` (`ns,left,right`),
  `camera.json`. Recordings live on the Pi in `~/recordings/<YYYY-MM-DD_HH-MM-SS>/`;
  `ssh indelible@raspberrypi.local` works from the Mac without a password.
- **Camera:** Camera Module 3 (imx708, standard lens), fixed focus at 1 m, locked
  exposure. The large frames come from the 2304x1296 full-field binned mode, so
  all frames share one camera and one set of lens parameters.
- **Tools** (owner left the choice to Claude):
  - COLMAP 4.2.1 from Homebrew (`brew install colmap`) for camera positions.
    No CUDA on a Mac, so feature extraction and matching run on the CPU.
  - Brush v0.3.0 (`brush-app-aarch64-apple-darwin.tar.xz` from
    github.com/ArthurBrussee/brush releases) for training the splat on the GPU,
    and as the viewer. It reads COLMAP output directly, has a CLI
    (`brush --help`, `--with-viewer`), and loads `.ply` splats.
  - Python 3 (the owner's is miniconda 3.13) for the one-command script, like
    the rest of `mac/`.
- **Memory:** everything must fit in 8 GB. Training images will likely need to be
  scaled down from 2304x1296; the builder picks the size that fits.
- **Time:** a few tens of minutes per room is fine (the owner accepted 20 to 60
  minutes as a guess). Progress must be visible so a long run doesn't look stuck.
- Repo conventions: Python scripts in `mac/` with pytest tests in `mac/tests/`;
  plain-language docs; HANDOFF.md kept current.

## Decided

- **Route:** recording → pick sharp frames → COLMAP (camera positions) → Brush
  (splat on the GPU) → walk around it. This was in the handoff and the owner
  agreed.
- **Gaussian splat**, not a mesh (Claude's call, owner agreed to the playback).
- **One command,** named in the plan, that:
  1. Takes either a recording folder on the Mac or a recording name on the Pi;
     with a Pi name it copies the recording over first (only the files it needs
     if that saves time: the large frames, `frames.csv`, `motors.csv`,
     `camera.json`).
  2. Picks 150 to 300 sharp large frames, spread over the whole drive.
  3. Runs COLMAP, then Brush, keeping all intermediate results in one output
     folder per room so a failed run can be resumed or inspected.
  4. Opens the finished room for walking around.
- **Frame picking uses the rover's own data** (Claude's call): drop frames taken
  while the rover spins in place (`motors.csv`: left and right of opposite sign
  and similar size), because they are blurred and a single camera can't get
  depth from spinning; avoid many near-identical frames while the rover stands
  still; within what's left, prefer the sharpest frames (a blur measure such as
  the variance of the Laplacian) and keep the picks spread evenly over time.
- **One shared camera** for all frames in COLMAP (they all come from the same
  lens and mode).
- **Output** goes outside the repo, one folder per room (e.g.
  `~/pathfinder-rooms/<recording name>/`) with the chosen images, the COLMAP
  model, the splat `.ply`, and a log.
- **Setup:** a documented one-time install of COLMAP and Brush; the command
  checks they're present and says exactly what to install if not. Python
  packages from pip (such as numpy and opencv-python-headless) are fine
  (Claude's call: the owner said "go ahead" and already uses pip for pygame-ce).
- **Fallback viewer form** (Claude's call), used only if Brush's viewer can't
  walk first-person: a local web page served from the Mac itself
  (`localhost`), using an existing open-source Gaussian splat renderer that
  draws with the Mac's GPU (WebGL or WebGPU), with WASD and mouse-look added.
  The command opens it in the browser. This is not "sharing on the web": nothing
  leaves the Mac. Keep the renderer's files in the repo or downloaded once by
  setup, so walking works offline; no npm build step or Rust toolchain.

## Left to the builder

- Script name, options and internal structure.
- Blur measure, thresholds, and the exact spin and stand-still rules (test them
  against the two real recordings in `~/pathfinder-recordings/`).
- COLMAP details: matcher (frames are a sequence, so a sequential matcher with
  some loop detection is the likely fit), camera model, whether to give COLMAP
  the known focal length (about 1690 px at 2304x1296: 4.74 mm lens, 1.4 µm pixels,
  2x2 binning) as a starting guess, and whether COLMAP's global mapper is faster
  here.
- Brush settings: training steps, image scale, export. Must stay inside 8 GB.
- **The walking viewer.** First try Brush's own viewer. If it can't do
  first-person walking (WASD plus mouse look, inside the room), build or adopt a
  small local viewer that loads the `.ply` and gives game-style controls. The
  anti-goal above decides: orbiting from outside is not enough.
- How progress is shown during the long steps.
- Whether a folder of plain photos (e.g. frames from a phone video) can also be
  used as input. HANDOFF.md suggests testing the 8 GB limit with a phone video;
  nice to have, not required.

## Done when

Two stages, the same way step 2 was handled (Claude's call):

1. **Built and checked:** the one command runs end to end on the 27 s recording
   (`~/pathfinder-recordings/2026-12-27_05-23-29`, about 267 large frames,
   some blurred by spinning) and opens a room you can walk through with WASD and
   the mouse, even if it looks rough. If COLMAP can't place enough of those
   frames for a walkable room, that is a finding to report with the numbers, not
   a reason to stop: the command must say clearly why it failed and what kind of
   recording would fix it. The 7 s recording (about 73 large frames) is below the
   150 target; the command should still try it, using all usable frames, and warn.
2. **Done:** the owner makes a longer, brighter recording (HANDOFF.md, "Do this
   next"), runs the command, and walks through a recognisable room. Frame
   picking and quality settings may be tuned against that recording then.
