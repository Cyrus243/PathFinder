# Control protocol

The Android app and `mac/drive.py` send this to the rover over TCP, port 3000.

Every message is one length byte followed by that many bytes. The length is
always 8 today; the rover skips any other message it doesn't know.

| Byte | Value |
|---|---|
| 0 | `0xFF` |
| 1, 2 | `1`, `2` |
| 3 | kind, see below |
| 4 | `0` |
| 5 | button |
| 6 | joystick |
| 7 | `0` |

| Kind | Meaning |
|---|---|
| 1 | A button was pressed |
| 2 | Right joystick (ignored) |
| 3 | Left joystick moved |
| 16 | "I repeat my state": see [Losing a controller](#losing-a-controller) |

**Joystick:** `angle / 15 << 3 | distance`. The angle is in degrees, 0 is right
and 90 is forward. The distance goes from 0 (let go) to 7.

| Button | Action |
|---|---|
| 1, 2, 4, 8 (up, down, left, right) | Move briefly |
| 16 (cross) | Stop, from any controller |
| 32 (square) | Spin left until the next command |
| 64 (circle) | Spin right until the next command |
| 128 (triangle) | Ignored |

## Several controllers

The controller that connected last drives. The others can only stop the rover.
After a stop, a stick or key that is still held is ignored until it is let go.

## Losing a controller

The rover stops when the driver disconnects. When the network drops without a
disconnect, it depends on the controller:

- One that sent kind 16 must send its state more often than every 500 ms.
  `mac/drive.py` does so every 100 ms.
- Others may stay silent while the stick is held still. The rover probes the
  connection instead, which takes about 3 seconds.

## From the rover

The rover sends the line `quit` before it shuts down.

## Motor feed

`pathfinder-rover` reports the wheel speeds on TCP port 3002 (`--motor-feed-port`).
It is read-only: anything sent to it is ignored.

It sends the current speeds as soon as a reader connects, then one text line each
time they change:

```
<ns>,<left>,<right>
```

`ns` is the time of the change in nanoseconds on the Pi's monotonic clock
(the same clock as the camera's frame timestamps). `left` and `right` go from
-1.000 (full reverse) to 1.000 (full forward). A reader that falls more than
64 KiB behind is disconnected, so the rover never waits for it.

## Video

`pathfinder-camera` sends live video on TCP port 3001 (`--video-port`). At most
two viewers at a time: a third replaces the one that connected first.

Every message from the camera is:

| Bytes | Value |
|---|---|
| 1 | type: `1` frame, `2` status |
| 4 | payload length, big-endian |
| n | payload |

**Frame payload:** frame number (4 bytes, big-endian), sensor time in
nanoseconds on the Pi's monotonic clock (8 bytes, big-endian), then one JPEG
(768x432). A viewer that can't keep up misses frames; it never gets half of one.

**Status payload,** once a second, one line of JSON:

```json
{"recording":true,"folder":"2026-12-27_10-00-00","seconds":42.1,"large_frames":421,"dropped":0,"motors":true,"error":""}
```

`dropped` counts frames the Pi couldn't write in time; `motors` says whether
the motor feed is connected; `error` is empty unless recording stopped because
of a problem.

A viewer sends single bytes:

| Byte | Action |
|---|---|
| `R` | Start recording (does nothing if already recording) |
| `S` | Stop recording |
| `L` | Measure the light again for 2 seconds, then lock exposure |
