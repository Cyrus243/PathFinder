#include "video/video_protocol.hpp"

#include <array>
#include <charconv>
#include <cmath>

namespace rover::video {
namespace {

void put_be(std::vector<std::uint8_t>& out, std::uint64_t value, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

std::vector<std::uint8_t> message(MessageType type, std::size_t payload_size) {
    std::vector<std::uint8_t> out;
    out.reserve(5 + payload_size);
    out.push_back(static_cast<std::uint8_t>(type));
    put_be(out, payload_size, 4);
    return out;
}

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}

std::string number(double value) {
    std::array<char, 32> text{};
    const auto rounded = std::round(value * 10) / 10;  // tenths are plenty for a display
    const auto result = std::to_chars(text.data(), text.data() + text.size(), rounded);
    return {text.data(), result.ptr};
}

const char* boolean(bool value) {
    return value ? "true" : "false";
}

}  // namespace

std::vector<std::uint8_t> encode_frame(std::uint32_t seq, std::uint64_t sensor_ns,
                                       std::span<const std::uint8_t> jpeg) {
    auto out = message(MessageType::Frame, 12 + jpeg.size());
    put_be(out, seq, 4);
    put_be(out, sensor_ns, 8);
    out.insert(out.end(), jpeg.begin(), jpeg.end());
    return out;
}

std::vector<std::uint8_t> encode_status(const Status& status) {
    const std::string json = std::string("{\"recording\":") + boolean(status.recording) +
                             ",\"folder\":" + quoted(status.folder) +
                             ",\"seconds\":" + number(status.seconds) +
                             ",\"large_frames\":" + std::to_string(status.large_frames) +
                             ",\"dropped\":" + std::to_string(status.dropped) +
                             ",\"motors\":" + boolean(status.motors) +
                             ",\"error\":" + quoted(status.error) + "}";
    auto out = message(MessageType::Status, json.size());
    out.insert(out.end(), json.begin(), json.end());
    return out;
}

std::vector<ViewerCommand> decode_commands(std::span<const std::uint8_t> bytes) {
    std::vector<ViewerCommand> commands;
    for (const auto byte : bytes) {
        if (byte == 'R') commands.push_back(ViewerCommand::StartRecording);
        if (byte == 'S') commands.push_back(ViewerCommand::StopRecording);
        if (byte == 'L') commands.push_back(ViewerCommand::Relock);
    }
    return commands;
}

}  // namespace rover::video
