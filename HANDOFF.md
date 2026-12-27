# Handoff

State of the work on 27 December 2026 (night, Canada), on branch `claude/vigilant-davinci-myrwue`.
Nothing is merged into `main` and there is no pull request.

## Goal

1. A good-looking 3D model of the rooms the rover drives through.
2. Later, a rover that drives itself.

Both the Android app and a Mac must be able to drive it. The code should stay
easy to maintain and extend, with clear separation between parts.

## Where things stand

| Step | State |
|---|---|
| 1. Motors, control and automatic stop in C++ | **Works on the real rover from the Mac.** Phone not tried yet |
| 2. Camera, live video, recording | **Done** ([plan](docs/superpowers/plans/2026-12-26-camera-video-recording.md)). Tried on the real rover; the owner accepted it. A longer, brighter recording is still wanted for step 3 |
| 3. 3D room on the Mac | **Built and checked** ([design](docs/superpowers/specs/2026-12-27-3d-room-design.md), [plan](docs/superpowers/plans/2026-12-27-3d-room.md)). The 27 s recording gives a rough but recognisable room. Done once a longer, brighter recording gives a room worth walking through |
| 4. Live SLAM on the Pi | Not started |
| 5. Self-driving | Not started |
| 6. Android app improvements (optional) | Not started |

What exists:

- `rover/`: the C++ program for the Pi. Structure, build and start on boot are in
  [rover/README.md](rover/README.md).
- `mac/drive.py`: keyboard control from the Mac, with the live video; R records.
  See [readme.md](readme.md).
- `mac/make_room.py`: one command from a recording to a 3D room you walk through
  (COLMAP on the CPU, Brush on the GPU). See [readme.md](readme.md).
- `rover/` also builds `pathfinder-camera`: live video on port 3001 and
  recordings in `~/recordings` on the Pi. The folder layout is in
  [rover/README.md](rover/README.md).
- `mac/check_recording.py`: checks a recording copied to the Mac.
- `protocol.md`: the messages between the controllers and the rover.
- `.github/workflows/rover.yml`: builds and tests `rover/` on GitHub.
- `main.py`, `scripts/`, `constants.py`: the old Python version. Keep it until the
  C++ one is proven on the rover, then remove it.

Tried on the real rover on 26 December, wheels lifted: built on the Pi, unit
tests pass, and the owner reported the Mac test working (`drive.py`: directions,
spins and stopping when the Mac's Wi-Fi goes off). In a simulated run the cut-off
stop took about 0.4 s. The Android app and the systemd service have not been tried.

## The Pi, as found on 26 December

- Reach it with `ssh indelible@raspberrypi.local`: 192.168.2.36 on Wi-Fi
  (`Pricecap`), 192.168.2.118 on Ethernet. Debian 12 (bookworm).
- **The motor pins are on GPIO chip 15** (`pinctrl-rp1`), not 0 or 4. Always run
  `./build/pathfinder-rover --gpiochip 15`. `gpiodetect` lists the chips.
- The C++ program is built in `~/pathfinder-handoff/rover`. `~/vscode/pathfinder`
  is an older copy with unsaved work on a local branch (`feature-command-parser`):
  leave it alone.
- **Camera:** a standard Camera Module 3 (imx708, not the wide one) on CAM0.
  Modes: 1536x864 at 120 fps, 2304x1296 at 56 fps, 4608x2592 at 14 fps.
  libcamera 0.5.2 and rpicam-apps 1.9.0 are installed. If it isn't detected,
  reseat the ribbon cable with the power off: it only showed up after that.
- **Wi-Fi is shared with the map-five project.** map-five puts Nexmon CSI firmware
  on the Wi-Fi chip, which stops the Pi from using Wi-Fi as a normal connection
  (it joins, but gets no address). The normal firmware is on now. To switch, then
  restart:
  `sudo update-alternatives --set cyfmac43455-sdio.bin /lib/firmware/cypress/cyfmac43455-sdio-standard.bin`
  (normal) or `... /usr/lib/firmware/nexmon/brcmfmac43455-sdio.bin` (Nexmon).
  A USB Wi-Fi adapter would let both projects work without switching.
- A program started over SSH stops when that SSH session closes. Keep the
  terminal open, or use the systemd service.

## Do this next

**Finish step 3: a recording worth walking through.**

Step 3 was built and tried on 27 December on the 27 s recording
(`2026-12-27_05-23-29`): 71 of 267 frames were picked (the rest were spinning or
standing still), COLMAP placed 41 of them in 26 s, and Brush trained for 21
minutes on the GPU. Peak memory was 1.8 GB and the Mac stayed usable. The room
opens and is recognisable (floor, wall heater, a bag) but rough: 17,731 splats
from dark frames. The 7 s recording is too short: COLMAP placed none of its 34
frames, and the command says so.

Later on 27 December a 69 s drive in curves with no spinning
(`2026-12-27_07-19-48`, brighter: gain 4 to 6 instead of 16) gave a much clearer
room: 250 frames picked, COLMAP placed 81 in 4 pieces (largest used) in 2.5
minutes, Brush made 56,416 splats in 63 minutes (slower with Chrome open and the
Mac swapping). Door frames, hinges and the wooden floor are sharp. Two earlier
tries that day died: the Pi browned out ("Undervoltage detected!" in
`journalctl -k`) when the motors pulled current on a weak battery. Charge it, or
power the Pi from a power bank. Tapping the keys gave a recording with only
12 s of movement: hold them instead.

Now record again with as much light as possible, at speed 3 or 4, in curves with
no spinning and few stops, for 2 to 3 minutes, then make the room straight from
the Pi:

```sh
cd ~/pathfinder-handoff/rover
./build/pathfinder-rover --gpiochip 15
./build/pathfinder-camera
# on the Mac: python3 mac/drive.py 192.168.2.36, L, then R ... R
python3 mac/make_room.py <recording name, e.g. 2026-12-28_10-00-00>
```

Over Wi-Fi the copy takes about 3 minutes for 2 minutes of recording (361 MB).
If the room can't be made bright enough, raising the 10 ms exposure cap in
`src/video/exposure.hpp` trades blur for brightness. Expect Brush to take 20 to
30 minutes; `--steps 5000` gives a quicker, rougher first look.

Things learned on this Mac (COLMAP 4.2.1 from Homebrew, M2, 8 GB):
- Full-size SIFT on 8 threads swapped the Mac to a crawl (35 s a picture).
  Feature extraction is capped at 1600 px and 4 threads.
- The default CPU matcher crashes in Homebrew's faiss 1.16.1; the brute-force
  matcher is used instead.
- Brush trains silently; the command prints "still running" every minute.

Still open from step 1: drive from the Android app (forward, back, curves, square
and circle to spin), and try the systemd services.

## The plan for the remaining steps

**2. Camera, live video, recording**
- Use libcamera from C++, in a new folder under `rover/src`.
- Lock focus and exposure, and timestamp every frame.
- Produce a small fast stream for live view and SLAM, and larger sharp frames for
  the 3D model.
- Send video on its own connection, so it can never delay a stop command. The
  control program is a single thread, so camera work must not run on it.
- Show the video in the Mac window, with R to record. Save motor commands too.
- Done when two clean minutes are recorded while driving.

**3. 3D room on the Mac**
- One command: copy the recording, pick 150 to 300 sharp frames, run COLMAP, then
  Brush (or OpenSplat). A short Python script is enough here.
- Done when you can move around the room in 3D.
- This can be tried today with a phone video, to see if 8 GB of memory is enough.
  Move sideways while filming instead of turning on the spot.

**4. Live SLAM on the Pi**
- Calibrate the camera with a printed checkerboard.
- Try stella_vslam on step 2 recordings first, then live, as a separate process so
  that a crash can't affect the motors. ORB-SLAM3 is the fallback.
- Show the path and the map points in the Mac window.
- Done when it tracks a full lap and recognises its starting point.

**5. Self-driving**
- Choose wheel encoders or a depth camera, then add real scale, an obstacle map
  and "go to this point".

**6. Android app** ([gamepad](https://github.com/Cyrus243/gamepad))
- Repeat the joystick state every 100 ms and send message kind 16, for the fast stop.
- Fix the `quit` message, which never reaches the screen: `NetworkService.message`
  makes a new flow each time it is read.

## Decisions and why

- **Hardware:** Raspberry Pi 5, Camera Module 3 (standard lens, confirmed on
  26 December) and an M2 Mac with 8 GB. There is a second wide-angle camera whose
  exact model is unknown. No NVIDIA GPU.
- **The detailed model is built after the drive, on the Mac.** Building it live, with
  MASt3R-SLAM for example, needs a large NVIDIA GPU. If the Mac can't cope, a rented
  RTX 4090 was listed at about $0.35 to $0.90 an hour in December 2026.
- **C++ on the Pi, existing tools on the Mac.** The camera and SLAM libraries are C++,
  and lgpio is C. COLMAP and Brush are ready-made programs.
- **stella_vslam before ORB-SLAM3:** it saves and reloads maps, and its BSD licence is
  more permissive than GPLv3. No confirmed Pi 5 install guide was found.
- **One camera gives shape, not size.** Real distances need encoders or a depth
  camera. An IMU alone is a weak fix on a rover that drives straight.
- **Don't spin on the spot while mapping.** One camera can't measure depth that way.
  Drive in curves.
- **The last controller to connect drives, and any can stop.** The app is silent while
  the stick is held still, so silence alone can't mean "stop" for it.

## Known limits

- Anyone on the same Wi-Fi can drive the rover: there is no password.
- The program's default `--gpiochip 0` doesn't exist on this Pi; finding the chip
  by its name (`pinctrl-rp1`) would remove the need for the option.
- Bluetooth is not carried over to C++, and `launch_ble_server` in `main.py` is broken.
- `scripts/core/udp_packet.py` stops rebuilding frames after 256, because the frame
  number wraps to 0. Don't reuse it as is for the video.
- `readme.md` mentions a `requirements.txt` that doesn't exist.

## Reading

- [Introduction to Visual SLAM](https://github.com/gaoxiang12/slambook-en): chapters 4
  and 6 for calibration and tracking, 7 to 10 for live SLAM, 11 for dense models.
- [SLAM Handbook](https://github.com/SLAM-Handbook-contributors/slam-handbook-public-release):
  chapters 5, 7, 11 and 13.
- [SLAM speed on the Pi 5](https://arxiv.org/pdf/2611.16472): with a depth camera,
  ORB-SLAM3 took about 62 ms per frame at 640x480 and 42 ms at 320x240.
- [Scale error with one camera and an IMU](https://arxiv.org/pdf/2603.26740)
