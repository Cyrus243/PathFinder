# Rover program

The C++ program that runs on the Raspberry Pi. It takes commands from the
Android app and the Mac ([protocol](../protocol.md)) and drives the motors.

## Structure

| Folder | Job | May use |
|---|---|---|
| `src/drive` | The rules: who drives, when to stop, how fast each side turns | nothing else |
| `src/protocol` | Bytes to commands | `drive` |
| `src/net` | TCP connections | `drive`, `protocol` |
| `src/hardware` | Motor pins, or a simulation | `drive` |
| `src/main.cpp` | Options, and connecting the parts | everything |

`drive` knows nothing about sockets, pins or the clock, so its safety rules are
tested without a rover. To support other motors, implement `Motors`. To add
another way to control the rover, turn its input into a `Command` and pass it to
`DriveController`.

Everything runs on one thread. `DriveController` is not thread-safe.

## Build and test

On the Pi:

```sh
sudo apt install cmake g++ git liblgpio-dev libturbojpeg0-dev libcamera-dev
cmake -B build
cmake --build build
ctest --test-dir build
```

Without `lgpio`, on a Mac for example, it builds for `--simulate` only.

## Run

```sh
./build/pathfinder-rover --simulate   # prints speeds, moves nothing
./build/pathfinder-rover              # drives the motors
```

It can't run at the same time as the Python `main.py`: both need port 3000 and
the motor pins.

## Start on boot

```sh
sudo cmake --install build
sudo cp deploy/pathfinder-rover.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now pathfinder-rover
journalctl -u pathfinder-rover -f     # follow the log
```
