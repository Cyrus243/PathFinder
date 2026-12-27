# Step 2: Camera, Live Video and Recording — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Watch the rover's camera live in the Mac's drive window, press R to record, and get a folder on the Pi with timestamped sharp frames, a fast low-resolution stream and the motor speeds, good enough for step 3 (3D room) and step 4 (SLAM).

**Architecture:** A new program, `pathfinder-camera`, runs beside `pathfinder-rover` as its own process, so a camera crash or stall can never delay a stop command. It captures two streams from libcamera at once (large frames for the 3D model, small frames for live view and SLAM), sends the small ones as JPEG to viewers on port 3001, and while recording writes both to `~/recordings/<time>/` on the Pi. `pathfinder-rover` gains a read-only motor feed on port 3002 that the camera program writes into the recording. `mac/drive.py` shows the video and sends R.

**Tech Stack:** C++20, CMake, libcamera ≥ 0.5 (Pi has 0.5.2), libturbojpeg, doctest; Python 3 with pygame-ce 2.5.9 and pytest on the Mac.

**Spec:** [HANDOFF.md](../../../HANDOFF.md), section "The plan for the remaining steps", step 2. Hardware facts confirmed on 26 December 2026 are in HANDOFF.md, "Where things stand".

## Global Constraints

- `pathfinder-rover` stays single-threaded and must never wait on the camera or on a slow reader. No camera code goes into it.
- `src/drive` may use nothing else (rover/README.md, Structure). New folders: `src/video` (pure logic, no sockets, no libcamera), `src/camera` (libcamera only), `src/net` (sockets).
- Builds warning-free under `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`; CI builds with `-DCMAKE_COMPILE_WARNING_AS_ERROR=ON`.
- The camera program builds only when `pkg-config libcamera` ≥ 0.5 is found (Pi). Everything in `src/video` and `src/net` builds and is tested on GitHub's Ubuntu 24.04 and on a Mac.
- The Pi 5 has no hardware H.264 encoder: frames are JPEG, encoded with libturbojpeg.
- Ports: 3000 control (unchanged), 3001 video, 3002 motor feed.
- Camera: Camera Module 3 (imx708, standard lens) on CAM0. Sensor mode 2304×1296, 30 frames a second (`FrameDurationLimits` 33333 µs both ends).
- Streams: large 2304×1296 YUV420, small 768×432 YUV420. JPEG quality 90 for large, 75 for small.
- Recording: every small frame; every 3rd large frame (10 a second). Folder `~/recordings/YYYY-MM-DD_HH-MM-SS/` (Pi local time).
- Focus is fixed: `LensPosition` from `--lens-position`, default 1.0 dioptre (1 m). Exposure and white balance run automatically for 2 seconds after start (or after an L key), then lock. Locked exposure is at most 10000 µs, gain at most 16.
- Timestamps are the frame's libcamera `SensorTimestamp` (ns) and, for motors, `std::chrono::steady_clock` (CLOCK_MONOTONIC). On the Pi these share an origin; Task 7 checks it.
- On the Pi: run both programs with `--gpiochip 15` for the rover. `main.py` must not be running.

## Review Focus

1. **The Mac's Wi-Fi drops while recording.** Recording on the Pi carries on untouched; the viewer reconnects when the network is back. → Task 6 test "a viewer that vanishes mid-frame is dropped without error"; Task 7 manual check.
2. **The SD card fills up or a write fails.** Recording stops by itself, status reports the error, live view continues. → Task 5 test "a write failure stops the recording and reports it".
3. **Recording while `pathfinder-rover` isn't running.** Frames are still recorded; `motors.csv` has only its header; status says `"motors":false`. → Task 1 test "a refused feed connection reports not connected".
4. **R pressed twice, or S while not recording.** Neither does anything; one key press never makes two folders. → Task 5 test "start while recording keeps the same folder".
5. **A slow viewer (weak Wi-Fi).** The camera loop never waits on it; that viewer misses frames, others don't. → Task 6 test "a viewer that doesn't read misses frames and never blocks".

---

### Task 1: Motor feed from the rover program

**Files:**
- Create: `rover/src/net/socket_util.hpp`, `rover/src/net/socket_util.cpp` (move `check`, `set_option`, `set_nonblocking`, `is_temporary`, `listen_on` out of `control_server.cpp`'s anonymous namespace)
- Create: `rover/src/net/motor_feed.hpp`, `rover/src/net/motor_feed.cpp`
- Modify: `rover/src/net/control_server.cpp` (use socket_util), `rover/src/main.cpp`, `rover/CMakeLists.txt`, `rover/tests/CMakeLists.txt`, `protocol.md`
- Test: `rover/tests/motor_feed_test.cpp`

**Interfaces:**
- Produces, in namespace `rover`:
  - `std::string format_motor_line(Clock::time_point t, WheelSpeeds s)` → `"<ns since steady_clock epoch>,<left>,<right>\n"`, speeds with 3 decimals.
  - `class MotorFeed { MotorFeed(std::uint16_t port); std::uint16_t port() const; void poll(); void publish(Clock::time_point t, WheelSpeeds s); std::size_t subscribers() const; }` — `poll()` accepts without waiting; `publish` sends to every subscriber without blocking and drops any subscriber whose unsent data would exceed `MotorFeed::kMaxBacklog = 64 * 1024` bytes.
  - `class ReportingMotors : public Motors { ReportingMotors(Motors& inner, MotorFeed& feed); void set(WheelSpeeds) override; }` — forwards to `inner` first, then `feed.publish(Clock::now(), s)`.
  - `class MotorFeedClient { MotorFeedClient(std::string host, std::uint16_t port); bool connected() const; std::vector<std::string> read_lines(); }` — non-blocking; `read_lines()` tries to (re)connect at most once a second when not connected, returns complete lines without `\n`, never throws on a refused or lost connection.

- [ ] **Step 1: Move the socket helpers to `socket_util` and rebuild; existing `ctest --test-dir build` still passes.**

- [ ] **Step 2: Write the failing tests in `motor_feed_test.cpp`**

```cpp
TEST_CASE("format_motor_line") {
    const auto t = Clock::time_point(std::chrono::nanoseconds(1'500'000'000));
    CHECK(format_motor_line(t, {0.5, -1}) == "1500000000,0.500,-1.000\n");
}
TEST_CASE("a subscriber receives each change") {
    // MotorFeed on port 0, connect a MotorFeedClient to 127.0.0.1:feed.port(),
    // feed.poll(), publish {0.25, 0.25} then kStopped,
    // read_lines() (retry up to 1 s) == {"<ns>,0.250,0.250", "<ns>,0.000,0.000"}
}
TEST_CASE("ReportingMotors forwards first, then publishes") {
    // FakeMotors inner; set({1, -1}); inner.speeds == {1, -1}; subscriber gets one line
}
TEST_CASE("a subscriber that doesn't read is dropped and never blocks") {
    // raw socket, SO_RCVBUF 4096, never recv; publish 100000 times;
    // whole loop finishes in < 1 s and feed.subscribers() == 0
}
TEST_CASE("a refused feed connection reports not connected") {
    // MotorFeedClient("127.0.0.1", <a port nobody listens on>);
    // read_lines().empty() and !connected(), no exception
}
```

- [ ] **Step 3: Run `cmake --build build && ./build/tests/rover_tests -tc="*feed*,*Reporting*"`; expect build failure (MotorFeed undefined).**

- [ ] **Step 4: Implement `motor_feed.hpp/.cpp`.** Each subscriber keeps a `std::string pending`; `publish` appends, then `send(..., MSG_NOSIGNAL)` as much as the socket takes.

- [ ] **Step 5: Wire into `main.cpp`.** New option `--motor-feed-port N` (default 3002, added to `kUsage`). `run()` wraps the motors: `ReportingMotors reporting(*motors, feed)` and passes `reporting` to `DriveController`; call `feed.poll()` after `server.poll(kTick)`. `--stop-motors` still returns before any socket is opened.

- [ ] **Step 6: Run all tests; expect PASS. Run `./build/pathfinder-rover --simulate`, connect with `nc localhost 3002` and drive with `mac/drive.py localhost`: one line per speed change.**

- [ ] **Step 7: Document port 3002 in `protocol.md` (new section "Motor feed"): one text line per speed change, `ns,left,right`, read-only, slow readers are disconnected.**

- [ ] **Step 8: Commit** — `git commit -m "Add a motor feed so recordings can include motor speeds"`

---

### Task 2: Video protocol

**Files:**
- Create: `rover/src/video/video_protocol.hpp`, `rover/src/video/video_protocol.cpp`
- Modify: `rover/CMakeLists.txt` (new library `video_core`: everything in `src/video`), `rover/tests/CMakeLists.txt`, `protocol.md`
- Test: `rover/tests/video_protocol_test.cpp`

**Interfaces:**
- Produces, namespace `rover::video`:
  - `enum class MessageType : std::uint8_t { Frame = 1, Status = 2 };`
  - `std::vector<std::uint8_t> encode_frame(std::uint32_t seq, std::uint64_t sensor_ns, std::span<const std::uint8_t> jpeg);`
  - `struct Status { bool recording; std::string folder; double seconds; std::uint64_t large_frames; std::uint64_t dropped; bool motors; std::string error; };`
  - `std::vector<std::uint8_t> encode_status(const Status&);` — payload is one-line JSON with exactly the keys `recording, folder, seconds, large_frames, dropped, motors, error` (strings escaped for `"` and `\`).
  - `enum class ViewerCommand { StartRecording, StopRecording, Relock };` and `std::vector<ViewerCommand> decode_commands(std::span<const std::uint8_t>);` — bytes `'R'`, `'S'`, `'L'`; any other byte is ignored.

Wire format, every message: `type (1 byte) | payload length (4 bytes, big-endian) | payload`. Frame payload: `seq (4, BE) | sensor_ns (8, BE) | JPEG`.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("frame message layout") {
    const std::vector<std::uint8_t> jpeg{0xFF, 0xD8, 0xFF, 0xD9};
    const auto m = encode_frame(7, 0x0102030405060708, jpeg);
    CHECK(m == std::vector<std::uint8_t>{1, 0, 0, 0, 16, 0, 0, 0, 7,
                                         1, 2, 3, 4, 5, 6, 7, 8, 0xFF, 0xD8, 0xFF, 0xD9});
}
TEST_CASE("status message is JSON") {
    const auto m = encode_status({true, "2026-12-27_10-00-00", 1.5, 15, 0, false, "disk \"full\""});
    CHECK(m[0] == 2);
    CHECK(std::string(m.begin() + 5, m.end()) ==
          R"({"recording":true,"folder":"2026-12-27_10-00-00","seconds":1.5,"large_frames":15,"dropped":0,"motors":false,"error":"disk \"full\""})");
}
TEST_CASE("viewer commands") {
    const std::vector<std::uint8_t> bytes{'R', 'x', 'S', 'L'};
    CHECK(decode_commands(bytes) == std::vector{ViewerCommand::StartRecording,
                                                ViewerCommand::StopRecording, ViewerCommand::Relock});
}
```

- [ ] **Step 2: Run them; expect build failure.**
- [ ] **Step 3: Implement `video_protocol.cpp`.**
- [ ] **Step 4: Run them; expect PASS.**
- [ ] **Step 5: Add a "Video" section to `protocol.md` with the tables above.**
- [ ] **Step 6: Commit** — `git commit -m "Add the video protocol"`

---

### Task 3: JPEG encoder

**Files:**
- Create: `rover/src/video/jpeg_encoder.hpp`, `rover/src/video/jpeg_encoder.cpp`
- Modify: `rover/CMakeLists.txt` (find `turbojpeg.h` and `libturbojpeg`; required for `video_core`), `.github/workflows/rover.yml` (apt install `libturbojpeg0-dev`), `rover/README.md` (apt line gains `libturbojpeg0-dev libcamera-dev`)
- Test: `rover/tests/jpeg_encoder_test.cpp`

**Interfaces:**
- Produces, namespace `rover::video`:
  - `struct Yuv420View { int width; int height; const std::uint8_t* y; const std::uint8_t* u; const std::uint8_t* v; int y_stride; int uv_stride; };`
  - `class JpegEncoder { JpegEncoder(); ~JpegEncoder(); std::vector<std::uint8_t> encode(const Yuv420View& frame, int quality); }` — one `tjhandle` per encoder, reused; uses `tjCompressFromYUVPlanes` with the strides (libcamera pads rows); throws `std::runtime_error` with `tjGetErrorStr2`.

- [ ] **Step 1: Write the failing test** — "encodes a padded grey frame": build a 768×432 frame with `y_stride = 832`, `uv_stride = 416`, all bytes 128; `encode(frame, 75)` starts with `0xFF 0xD8`, and `tjDecompressHeader3` on it gives width 768, height 432.
- [ ] **Step 2: Run it; expect build failure.**
- [ ] **Step 3: Implement `jpeg_encoder.cpp`.**
- [ ] **Step 4: Run it; expect PASS. On the Pi: `sudo apt install libturbojpeg0-dev libcamera-dev` first.**
- [ ] **Step 5: Commit** — `git commit -m "Add a JPEG encoder for camera frames"`

---

### Task 4: Exposure lock and frame sampling

**Files:**
- Create: `rover/src/video/exposure.hpp`, `rover/src/video/exposure.cpp`
- Test: `rover/tests/exposure_test.cpp`

**Interfaces:**
- Produces, namespace `rover::video`:
  - `struct Exposure { int exposure_us; double gain; double red_gain; double blue_gain; };`
  - `Exposure lock_exposure(Exposure settled, int max_exposure_us = 10000, double max_gain = 16.0);` — if `settled.exposure_us > max_exposure_us`: `gain = min(gain * exposure_us / max_exposure_us, max_gain)` and `exposure_us = max_exposure_us`. Colour gains pass through unchanged.
  - `bool keep_large_frame(std::uint64_t frames_since_start, int every = 3);` — true for 0, 3, 6, …

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("short exposures are kept as they are") {
    CHECK(lock_exposure({8000, 2.0, 1.8, 1.5}) == Exposure{8000, 2.0, 1.8, 1.5});
}
TEST_CASE("long exposures are shortened and the gain raised to match") {
    CHECK(lock_exposure({20000, 2.0, 1.8, 1.5}) == Exposure{10000, 4.0, 1.8, 1.5});
}
TEST_CASE("gain never passes the limit") {
    CHECK(lock_exposure({40000, 8.0, 1, 1}).gain == 16.0);
}
TEST_CASE("every third large frame is kept") {
    CHECK(keep_large_frame(0)); CHECK_FALSE(keep_large_frame(1));
    CHECK_FALSE(keep_large_frame(2)); CHECK(keep_large_frame(3));
}
```

(`Exposure` gets `bool operator==(const Exposure&) const = default;`.)

- [ ] **Step 2: Run them; expect build failure.**
- [ ] **Step 3: Implement `exposure.cpp`.**
- [ ] **Step 4: Run them; expect PASS.**
- [ ] **Step 5: Commit** — `git commit -m "Add the exposure lock and frame sampling rules"`

---

### Task 5: Recorder

**Files:**
- Create: `rover/src/video/recorder.hpp`, `rover/src/video/recorder.cpp`
- Test: `rover/tests/recorder_test.cpp`

**Interfaces:**
- Consumes: `Status` (Task 2), `Exposure` (Task 4).
- Produces, namespace `rover::video`:
  - `class Recorder { explicit Recorder(std::filesystem::path root, std::function<void()> before_each_write = {}); ~Recorder(); std::string start(std::string folder_name, const std::string& camera_json); void stop(); bool recording() const; void add_small(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg); void add_large(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg); void add_motor_line(const std::string& line); Status status(bool motors_connected) const; static constexpr std::size_t kQueueLimit = 64; }`
  - Folder layout under `root/folder_name/`: `camera.json` (written by `start`), `small/<seq 6 digits>.jpg`, `large/<seq 6 digits>.jpg`, `frames.csv` (header `seq,sensor_ns,stream,file`), `motors.csv` (header `ns,left,right`).
  - All file writing happens on one writer thread inside `Recorder`; the `add_*` calls only queue and return. When the queue holds `kQueueLimit` items, the new item is dropped and `dropped` grows. `stop()` writes everything already queued, then returns. `start` while recording returns the current folder and does nothing else; `stop` while not recording does nothing. A failed write stops the recording and sets `Status::error` to the failure's text.
  - `std::string folder_name_for(std::chrono::system_clock::time_point)` → `"YYYY-MM-DD_HH-MM-SS"` in local time.

- [ ] **Step 1: Write the failing tests** (each in a fresh `std::filesystem::temp_directory_path() / "recorder-test-<random>"`)

```cpp
TEST_CASE("a recording has its frames, index and motors") {
    // start("r1", "{}"); add_small(0, 100, {0xFF,0xD8}); add_large(0, 100, {0xFF,0xD8});
    // add_motor_line("100,0.500,0.500"); stop();
    // files small/000000.jpg, large/000000.jpg, camera.json exist;
    // frames.csv == "seq,sensor_ns,stream,file\n0,100,small,small/000000.jpg\n0,100,large,large/000000.jpg\n"
    // motors.csv == "ns,left,right\n100,0.500,0.500\n"
}
TEST_CASE("start while recording keeps the same folder") {
    // start("a","{}") == "a"; start("b","{}") == "a"; folder b doesn't exist
}
TEST_CASE("frames added while not recording are ignored") {
    // add_small before start; after start+stop, small/ is empty
}
TEST_CASE("a full queue drops frames and counts them") {
    // before_each_write blocks on a latch, so the writer thread holds 1 item and the
    // queue fills; add kQueueLimit + 6 frames; status(false).dropped == 5; release latch
}
TEST_CASE("a write failure stops the recording and reports it") {
    // start("r","{}"), then remove write permission on root/r/small (chmod 0500);
    // add_small(...); wait up to 1 s for !recording(); status(false).error is not empty
}
```

- [ ] **Step 2: Run them; expect build failure.**
- [ ] **Step 3: Implement `recorder.cpp`** (queue: `std::deque` + `std::mutex` + `std::condition_variable`; the writer thread starts in the constructor and joins in the destructor).
- [ ] **Step 4: Run them; expect PASS. Run them under `-fsanitize=thread` once: `cmake -B build-tsan -DCMAKE_CXX_FLAGS=-fsanitize=thread && cmake --build build-tsan && ./build-tsan/tests/rover_tests -tc="*record*,*queue*,*write*"`; expect no reports.**
- [ ] **Step 5: Commit** — `git commit -m "Add the recorder that writes frames and motor speeds on its own thread"`

---

### Task 6: Video server

**Files:**
- Create: `rover/src/net/video_server.hpp`, `rover/src/net/video_server.cpp`
- Test: `rover/tests/video_server_test.cpp`

**Interfaces:**
- Consumes: `encode_frame`, `encode_status`, `decode_commands`, `ViewerCommand` (Task 2); `socket_util` (Task 1).
- Produces, namespace `rover`:
  - `class VideoServer { VideoServer(std::uint16_t port); std::uint16_t port() const; std::vector<video::ViewerCommand> poll(); void send_frame(const std::vector<std::uint8_t>& message); void send_status(const std::vector<std::uint8_t>& message); std::size_t viewers() const; static constexpr std::size_t kMaxViewers = 2; }`
  - `poll()` never waits: accepts (refusing beyond `kMaxViewers`), reads commands, drops viewers that closed or errored.
  - A viewer with an unfinished message skips `send_frame` until it catches up (whole frames only, never half); `send_status` is always queued. Sends use `MSG_NOSIGNAL` and never block.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("a viewer receives frames and sends commands") {
    // server on port 0; connect; poll(); send_frame(encode_frame(1, 2, {0xFF,0xD8}));
    // client reads exactly that message; client sends "R"; poll() == {StartRecording}
}
TEST_CASE("a viewer that doesn't read misses frames and never blocks") {
    // two clients; client A SO_RCVBUF 4096 and never reads; client B reads in a thread;
    // send 300 frames of 50 kB each with poll() between; loop takes < 2 s;
    // B received whole frames with increasing seq, the last one among them;
    // A's socket is still open and what A can read is whole frames only
}
TEST_CASE("a viewer that vanishes mid-frame is dropped without error") {
    // client connects, server sends a 1 MB frame, client closes immediately;
    // a few poll()/send_frame calls later viewers() == 0, no exception, no SIGPIPE
}
TEST_CASE("a third viewer is refused") {
    // three clients; after poll(), viewers() == 2 and the third sees EOF
}
```

- [ ] **Step 2: Run them; expect build failure.**
- [ ] **Step 3: Implement `video_server.cpp`.**
- [ ] **Step 4: Run them; expect PASS.**
- [ ] **Step 5: Commit** — `git commit -m "Add the video server"`

---

### Task 7: The camera program

Runs only on the Pi; its pieces were tested in Tasks 1–6, so this task is checked by running it.

**Files:**
- Create: `rover/src/camera/libcamera_source.hpp`, `rover/src/camera/libcamera_source.cpp`
- Create: `rover/src/camera_main.cpp`
- Create: `rover/deploy/pathfinder-camera.service`
- Modify: `rover/CMakeLists.txt` (`pkg_check_modules(LIBCAMERA libcamera>=0.5)`; build `pathfinder-camera` only if found, with a message otherwise), `rover/README.md`

**Interfaces:**
- Consumes: Tasks 1–6.
- Produces, namespace `rover::camera`:
  - `struct CapturedFrame { std::uint32_t seq; std::uint64_t sensor_ns; video::Yuv420View small; video::Yuv420View large; video::Exposure metadata; };` — `seq` counts from 0 at start; the views stay valid until `release()`.
  - `class LibcameraSource { LibcameraSource(double lens_position); ~LibcameraSource(); std::optional<CapturedFrame> next(std::chrono::milliseconds max_wait); void release(); void set_exposure(const video::Exposure&); void set_auto_exposure(); std::string describe() const; }` — `describe()` returns the `camera.json` text: sensor model, both sizes and strides, lens position, locked exposure.

Approach: `CameraManager` → first camera → `generateConfiguration({StreamRole::VideoRecording, StreamRole::Viewfinder})`, sizes 2304×1296 and 768×432, both `formats::YUV420`, `validate()` must not return `Invalid` (warn on `Adjusted` and use the adjusted strides). Allocate with `FrameBufferAllocator`, `mmap` every plane once. `requestCompleted` runs on libcamera's thread: it only pushes the `Request*` onto a mutex-guarded queue; `next()` pops from it on the caller's thread. Start controls: `FrameDurationLimits {33333, 33333}`, `AfMode = AfModeManual`, `LensPosition = lens_position`, auto exposure and auto white balance on. Locking uses libcamera 0.5's `ExposureTimeMode = Manual` and `AnalogueGainMode = Manual` with `ExposureTime`, `AnalogueGain`, plus `AwbEnable = false` and `ColourGains` (check the names in `/usr/include/libcamera/libcamera/control_ids.h` on the Pi).

`camera_main.cpp` options: `--video-port` (3001), `--motor-feed host:port` (`127.0.0.1:3002`), `--recordings DIR` (`~/recordings`), `--lens-position D` (1.0), `--help`. Loop, one thread plus the recorder's:

1. `next(50ms)`; for each frame: encode `small` at quality 75 → `server.send_frame(encode_frame(...))`; if recording, `recorder.add_small(...)`, and if `keep_large_frame(frames since recording started)`, encode `large` at 90 and `recorder.add_large(...)`; `release()`.
2. 60 frames (2 s) after start or after `Relock`: `set_exposure(lock_exposure(latest metadata))`. `Relock` calls `set_auto_exposure()` and restarts the count.
3. `poll()` the server and act on commands; `StartRecording` → `recorder.start(folder_name_for(now), source.describe())`.
4. While recording, pass `motor_client.read_lines()` to `recorder.add_motor_line`.
5. Once a second, `server.send_status(encode_status(recorder.status(motor_client.connected())))`.
6. SIGINT/SIGTERM: stop the recorder (flushes), then exit.

- [ ] **Step 1: On the Pi, check the clocks agree.** In a scratch program (not committed), print `SensorTimestamp` of one frame next to `steady_clock::now()` taken in `requestCompleted`. Expected: they differ by less than 100 ms. If they don't, convert sensor time to steady_clock in `LibcameraSource` and note it in `camera.json`.
- [ ] **Step 2: Implement `libcamera_source.cpp` and `camera_main.cpp`; build on the Pi with no warnings.**
- [ ] **Step 3: Run `./build/pathfinder-camera` beside `./build/pathfinder-rover --gpiochip 15`.** Expected: it prints the sensor, both sizes and strides, then "locked exposure …" after about 2 s.
- [ ] **Step 4: From the Mac: `nc 192.168.2.36 3001 | head -c 200000 > /tmp/v.bin`, then `printf R | nc …` / `printf S | nc …`.** Expected: `v.bin` starts with byte 1; a folder appears in `~/recordings` with all the files from Task 5; `frames.csv` `sensor_ns` steps are 33.3 ms ± 1 ms; `motors.csv` has lines when driving.
- [ ] **Step 5: Kill the Mac's connection during a recording.** Expected: the recording keeps growing on the Pi.
- [ ] **Step 6: Run it under `top` for a minute while recording.** Expected: below 150 % CPU (of 400 %), `dropped` stays 0.
- [ ] **Step 7: Write `deploy/pathfinder-camera.service`** like `pathfinder-rover.service`, but `SupplementaryGroups=video`, `ExecStart=/usr/local/bin/pathfinder-camera --recordings /var/lib/pathfinder/recordings`, `StateDirectory=pathfinder/recordings`, no `ExecStopPost`. Add to the README's "Start on boot".
- [ ] **Step 8: Commit** — `git commit -m "Add the camera program: live video and recording"`

---

### Task 8: Video in the Mac's drive window

**Files:**
- Create: `mac/video.py`, `mac/tests/test_video.py`
- Modify: `mac/drive.py`, `readme.md` (`pip install pygame-ce pytest`)

**Interfaces:**
- Consumes: the wire format of Task 2.
- Produces:
  - `mac/video.py`: `class MessageReader: feed(data: bytes) -> list[tuple[int, bytes]]` (type, payload; keeps partial messages between calls); `parse_frame(payload: bytes) -> tuple[int, int, bytes]` (seq, sensor_ns, jpeg); `parse_status(payload: bytes) -> dict`; `class VideoLink: __init__(host, port=3001); start(); latest() -> tuple[bytes | None, dict | None, bool]` (newest JPEG, newest status, connected); `send(command: bytes)`; a background thread reads the socket and reconnects every 2 s when it can't connect or loses the link.
  - `mac/drive.py`: window 800×560; video at the top (scaled to 768×432), the help lines and status under it. New keys: R starts recording if `status["recording"]` is false, otherwise stops it (`b"R"` / `b"S"`); L sends `b"L"`. Status line: `"REC 01:42  1020 frames  0 dropped"` in red while recording, `"Video: not connected"` when the link is down, and `status["error"]` when not empty. Driving works with or without video. Add `"R: record     L: re-measure light"` to `HELP`.

- [ ] **Step 1: Write the failing tests in `mac/tests/test_video.py`**

```python
def test_reader_splits_messages_across_chunks():
    msg = bytes([1, 0, 0, 0, 14]) + (7).to_bytes(4, "big") + (9).to_bytes(8, "big") + b"\xff\xd8"
    r = MessageReader()
    assert r.feed(msg[:3]) == []
    assert r.feed(msg[3:] + msg) == [(1, msg[5:]), (1, msg[5:])]

def test_parse_frame():
    assert parse_frame((7).to_bytes(4, "big") + (9).to_bytes(8, "big") + b"\xff\xd8") == (7, 9, b"\xff\xd8")

def test_parse_status():
    assert parse_status(b'{"recording":true,"seconds":1.5}')["recording"] is True
```

- [ ] **Step 2: Run `python3 -m pytest mac/tests -q`; expect ImportError.**
- [ ] **Step 3: Implement `mac/video.py`.** Decode JPEG with `pygame.image.load(io.BytesIO(jpeg), "frame.jpg")` on the main thread only.
- [ ] **Step 4: Run the tests; expect PASS.**
- [ ] **Step 5: Change `drive.py`; run it against the Pi with both programs running.** Expected: live video, R shows REC and the timer, L re-measures the light in about 2 s, Esc leaves, the rover stops as before.
- [ ] **Step 6: Commit** — `git commit -m "Show live video in the drive window, with R to record"`

---

### Task 9: Recording check and step 2 done

**Files:**
- Create: `mac/check_recording.py`, `mac/tests/test_check_recording.py`
- Modify: `HANDOFF.md`, `readme.md`

**Interfaces:**
- Produces: `mac/check_recording.py <folder>` (a recording copied from the Pi with `scp -r`). `check(folder: Path) -> list[str]` returns the problems; the script prints them, or `"OK: <seconds> s, <n> small, <m> large frames, <k> motor lines"`, and exits 1 if there are problems. Problems: any gap between consecutive small frames above 50 ms; large frames fewer than 9 a second on average; a `frames.csv` row whose file is missing; `motors.csv` with no lines while frames span more than 10 s.

- [ ] **Step 1: Write failing tests** with tiny fake folders built in `tmp_path`: a clean one → `[]`; one with a 100 ms gap → one problem naming the seq; one with a missing file → one problem naming the file.
- [ ] **Step 2: Run them; expect failure. Implement; run them; expect PASS.**
- [ ] **Step 3: Acceptance on the real rover.** Drive in curves around the room for two minutes with R on, then `scp -r indelible@192.168.2.36:recordings/<folder> ~/pathfinder-recordings/` and run the check. Expected: `OK`, at least 120 s, about 3600 small and 1200 large frames, motor lines present. Open a few large frames: sharp, steady exposure.
- [ ] **Step 4: Update `HANDOFF.md`**: step 2 done, where recordings are, the folder layout, how to run both programs, and the next step (3: 3D room).
- [ ] **Step 5: Commit** — `git commit -m "Check recordings; step 2 done"`
