#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace rover::video {

// Messages between the camera program and its viewers (protocol.md, "Video").
// Every message: type (1 byte) | payload length (4 bytes, big-endian) | payload.

enum class MessageType : std::uint8_t { Frame = 1, Status = 2 };

// Payload: seq (4 bytes, BE) | sensor time in ns (8 bytes, BE) | JPEG.
std::vector<std::uint8_t> encode_frame(std::uint32_t seq, std::uint64_t sensor_ns,
                                       std::span<const std::uint8_t> jpeg);

struct Status {
    bool recording = false;
    std::string folder;
    double seconds = 0;
    std::uint64_t large_frames = 0;
    std::uint64_t dropped = 0;
    bool motors = false;
    std::string error;
};

// Payload: the status as one line of JSON.
std::vector<std::uint8_t> encode_status(const Status& status);

// What a viewer sends: one byte each.
enum class ViewerCommand { StartRecording, StopRecording, Relock };

// 'R', 'S' and 'L'; any other byte is ignored.
std::vector<ViewerCommand> decode_commands(std::span<const std::uint8_t> bytes);

}  // namespace rover::video
