# Rover programs

Two C++ programs for the Raspberry Pi ([protocol](../protocol.md)):

- `pathfinder-rover` takes commands from the Android app and the Mac and drives
  the motors. It also reports the wheel speeds (the motor feed).
- `pathfinder-camera` sends live video to the Mac and makes recordings for the
  3D model and SLAM. It is a separate process so that the camera can never delay
  a stop command, and a camera crash can't affect the motors.

## Structure

| Folder | Job | May use |
|---|---|---|
| `src/drive` | The rules: who drives, when to stop, how fast each side turns | nothing else |
| `src/protocol` | Bytes to commands | `drive` |
| `src/net` | TCP connections | `drive`, `protocol` |
| `src/hardware` | Motor pins, or a simulation | `drive` |
| `src/video` | Camera rules: JPEG, exposure lock, video messages, recording to disk | nothing else |
| `src/camera` | The camera, through libcamera | `video` |
| `src/main.cpp` | `pathfinder-rover`: options, and connecting the parts | everything but `video`, `camera` |
| `src/camera_main.cpp` | `pathfinder-camera`: options, and connecting the parts | everything but `drive`, `hardware` |

`drive` knows nothing about sockets, pins or the clock, so its safety rules are
tested without a rover. To support other motors, implement `Motors`. To add
another way to control the rover, turn its input into a `Command` and pass it to
`DriveController`.

`pathfinder-rover` runs on one thread. `DriveController` is not thread-safe.
`pathfinder-camera` has its main loop plus the `Recorder`'s writer thread, so the
SD card never holds up the video.

## Build and test

On the Pi:

```sh
sudo apt install cmake g++ git liblgpio-dev libturbojpeg0-dev libcamera-dev
cmake -B build
cmake --build build
ctest --test-dir build
```

Without `lgpio`, on a Mac for example, `pathfinder-rover` builds for `--simulate`
only. `pathfinder-camera` needs libcamera 0.5 or newer, so it is built on the Pi
only; its logic is tested everywhere. `libturbojpeg` is needed everywhere
(`brew install jpeg-turbo` on a Mac).

## Run

```sh
./build/pathfinder-rover --simulate   # prints speeds, moves nothing
./build/pathfinder-rover --gpiochip 15   # drives the motors (chip 15 on our Pi 5)
./build/pathfinder-camera             # live video on port 3001, recordings in ~/recordings
```

Then on the Mac, `python3 mac/drive.py <rover ip>` shows the video; R starts and
stops a recording. A recording is a folder named after its start time:

| File | Contents |
|---|---|
| `camera.json` | camera model, sizes, focus and the locked exposure |
| `small/000123.jpg` | every frame, 768x432, 30 a second |
| `large/000123.jpg` | every third frame, 2304x1296 |
| `frames.csv` | `seq,sensor_ns,stream,file` for every picture |
| `motors.csv` | `ns,left,right` for every wheel speed change |

All times are nanoseconds on the Pi's monotonic clock. Focus is fixed at 1 m
(`--lens-position`, in dioptres). Exposure is measured for 2 seconds after start,
or after L in the drive window, then locked, at most 10 ms to limit blur. In a
dim room that makes the pictures dark: turn the lights on.

It can't run at the same time as the Python `main.py`: both need port 3000 and
the motor pins.

## Start on boot

```sh
sudo cmake --install build
sudo cp deploy/pathfinder-rover.service deploy/pathfinder-camera.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now pathfinder-rover pathfinder-camera
journalctl -u pathfinder-rover -u pathfinder-camera -f   # follow the logs
```

The service's recordings are in `/var/lib/pathfinder/recordings`. Add
`--gpiochip 15` to `ExecStart` in `pathfinder-rover.service` on our Pi.
