#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "video/video_protocol.hpp"

namespace rover::video {

// "YYYY-MM-DD_HH-MM-SS" in local time: the name of a recording's folder.
std::string folder_name_for(std::chrono::system_clock::time_point t);

// Writes recordings to disk on its own thread, so the camera loop never waits for
// the SD card. A recording is a folder under root:
//
//   camera.json         how the camera was set up
//   small/000123.jpg    every small frame, named by frame number
//   large/000123.jpg    the large frames that were kept
//   frames.csv          seq,sensor_ns,stream,file
//   motors.csv          ns,left,right (lines from the motor feed)
//
// The add_* calls only queue. When kQueueLimit frames wait, new ones are dropped
// and counted. A failed write stops the recording and is reported in status().
class Recorder {
public:
    static constexpr std::size_t kQueueLimit = 64;

    // before_each_write runs on the writer thread before each write; tests use it.
    explicit Recorder(std::filesystem::path root, std::function<void()> before_each_write = {});
    // Finishes the recording, if any.
    ~Recorder();

    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // Starts a recording and returns its folder name. While recording, does nothing
    // and returns the current folder. Returns "" and sets the error if the folder
    // can't be made. first_motor_line, if given, is the speed already in effect.
    std::string start(std::string folder_name, const std::string& camera_json,
                      const std::string& first_motor_line = "");
    // Writes everything already queued, then closes the recording.
    void stop();
    bool recording() const;

    void add_small(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg);
    void add_large(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg);
    void add_motor_line(const std::string& line);

    Status status(bool motors_connected) const;

private:
    struct Item {
        enum class Kind { Small, Large, Motors } kind;
        std::uint32_t seq = 0;
        std::uint64_t sensor_ns = 0;
        std::vector<std::uint8_t> bytes;  // JPEG, or the motor line
    };

    void add_frame(Item::Kind kind, std::uint32_t seq, std::uint64_t sensor_ns,
                   std::vector<std::uint8_t> jpeg);
    void run();
    void write(const Item& item);  // throws std::runtime_error

    const std::filesystem::path root_;
    const std::function<void()> before_each_write_;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Item> queue_;
    std::size_t queued_frames_ = 0;
    bool busy_ = false;     // the writer thread is writing an item
    bool quit_ = false;
    bool recording_ = false;
    std::string folder_;
    std::string error_;
    std::uint64_t large_frames_ = 0;
    std::uint64_t dropped_ = 0;
    std::chrono::steady_clock::time_point started_{};

    // Used only by the writer thread while recording, and by start/stop when it's idle.
    std::ofstream frames_csv_;
    std::ofstream motors_csv_;

    std::thread writer_;
};

}  // namespace rover::video
