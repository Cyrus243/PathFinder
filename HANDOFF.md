# Handoff

State of the work on 27 December 2026, on branch `claude/vigilant-davinci-myrwue`.
Nothing is merged into `main` and there is no pull request.

## Goal

1. A good-looking 3D model of the rooms the rover drives through.
2. Later, a rover that drives itself.

Both the Android app and a Mac must be able to drive it. The code should stay
easy to maintain and extend, with clear separation between parts.

## Where things stand

| Step | State |
|---|---|
| 1. Motors, control and automatic stop in C++ | Written, **not yet tried on the real rover** |
| 2. Camera, live video, recording | Not started |
| 3. 3D room on the Mac | Not started |
| 4. Live SLAM on the Pi | Not started |
| 5. Self-driving | Not started |
| 6. Android app improvements (optional) | Not started |

What exists:

- `rover/`: the C++ program for the Pi. Structure, build and start on boot are in
  [rover/README.md](rover/README.md).
- `mac/drive.py`: keyboard control from the Mac. See [readme.md](readme.md).
- `protocol.md`: the messages between the controllers and the rover.
- `.github/workflows/rover.yml`: builds and tests `rover/` on GitHub.
- `main.py`, `scripts/`, `constants.py`: the old Python version. Keep it until the
  C++ one is proven on the rover, then remove it.

Checked with simulated motors only: the unit tests, `drive.py` against both rover
programs, and normal joystick positions giving the same motor speeds as Python.
With the network cut while driving, the rover stopped after 0.4 s for a Mac and
2.2 s for a simulated phone. The real Android app, the motor pins, the systemd
service and `drive.py` on a Mac have not been tried.

## Do this next

Lift the wheels off the ground and stop `main.py` first. On the Pi, from the
PathFinder folder:

```sh
git fetch && git checkout claude/vigilant-davinci-myrwue && git pull
sudo apt install cmake g++ git liblgpio-dev
cd rover
cmake -B build && cmake --build build
./build/pathfinder-rover
```

Then check:

1. Forward, back and both curves go the right way, from the phone and the Mac.
2. Spinning works: Q and E on the Mac, square (left) and circle (right) on the phone.
3. Turning off the Mac's Wi-Fi while driving stops the wheels.

If "open GPIO" fails, try `--gpiochip 4`: the number depends on the Pi's system
version. If a side turns the wrong way, the pins are at the top of
`rover/src/hardware/lgpio_motors.cpp`.

Before step 2, collect these from the Pi:

```sh
cat /etc/os-release            # decides which camera packages to use
rpicam-hello --list-cameras    # helps confirm which camera it is
```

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

- **Hardware:** Raspberry Pi 5, Camera Module 3 (believed to be the standard one, to
  be confirmed) and an M2 Mac with 8 GB. There is a second wide-angle camera whose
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
