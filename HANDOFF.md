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
| 2. Camera, live video, recording | **Built and checked on the Pi** ([plan](docs/superpowers/plans/2026-12-26-camera-video-recording.md)). Still to do: a real two-minute drive with the lights on |
| 3. 3D room on the Mac | Not started |
| 4. Live SLAM on the Pi | Not started |
| 5. Self-driving | Not started |
| 6. Android app improvements (optional) | Not started |

What exists:

- `rover/`: the C++ program for the Pi. Structure, build and start on boot are in
  [rover/README.md](rover/README.md).
- `mac/drive.py`: keyboard control from the Mac, with the live video; R records.
  See [readme.md](readme.md).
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

**Finish step 2 on the real rover.** Turn the room lights on: the exposure is
capped at 10 ms to avoid blur, so at night the frames come out dark. On the Pi,
in two terminals (or with the systemd services, not tried yet):

```sh
cd ~/pathfinder-handoff/rover
./build/pathfinder-rover --gpiochip 15
./build/pathfinder-camera
```

On the Mac: `python3 mac/drive.py 192.168.2.36`, press R, drive in curves around
the room for two minutes, press R again. Then copy and check it:

```sh
scp -r indelible@raspberrypi.local:recordings/<folder> ~/pathfinder-recordings/
python3 mac/check_recording.py ~/pathfinder-recordings/<folder>
```

Done when it prints `OK` with at least 120 s, and a few `large/` frames look
sharp. Over Wi-Fi the copy takes about 3 minutes (361 MB for 2 minutes);
Ethernet is faster.

Already checked on 27 December, with the rover simulated: 125.5 s recorded,
3769 small and 1257 large frames, nothing dropped, every small frame 33.3 ms
after the last, recording kept going when the Mac's connection was cut, and the
camera program used 46% of one core.

Then **step 3**: the 3D room on the Mac, from that recording.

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
