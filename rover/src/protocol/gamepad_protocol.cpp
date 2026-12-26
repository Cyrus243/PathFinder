#include "protocol/gamepad_protocol.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>

namespace rover {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::size_t kMessageSize = 8;
constexpr std::uint8_t kStart = 0xFF;
constexpr std::uint8_t kGamepad[] = {1, 2};

namespace kind {
constexpr std::uint8_t kButton = 1;
constexpr std::uint8_t kLeftJoystick = 3;
constexpr std::uint8_t kHeartbeats = 16;
}  // namespace kind

namespace button {
constexpr std::uint8_t kUp = 1;
constexpr std::uint8_t kDown = 2;
constexpr std::uint8_t kLeft = 4;
constexpr std::uint8_t kRight = 8;
constexpr std::uint8_t kCross = 16;
constexpr std::uint8_t kSquare = 32;
constexpr std::uint8_t kCircle = 64;
}  // namespace button

std::optional<Command> decode_button(std::uint8_t value) {
    switch (value) {
        case button::kUp: return Nudge{Direction::Forward};
        case button::kDown: return Nudge{Direction::Back};
        case button::kLeft: return Nudge{Direction::Left};
        case button::kRight: return Nudge{Direction::Right};
        case button::kCross: return Stop{};
        case button::kSquare: return Spin{Turn::Left};
        case button::kCircle: return Spin{Turn::Right};
        default: return std::nullopt;
    }
}

// The high 5 bits hold the angle in 15 degree steps, the low 3 the distance.
Joystick decode_joystick(std::uint8_t value) {
    const int steps = value >> 3;
    const double radius = (value & 0x07) / 7.0;
    if (radius == 0) return {};
    const double angle = steps * std::numbers::pi / 12;
    return {radius * std::cos(angle), radius * std::sin(angle)};
}

std::optional<Command> decode_message(Bytes message) {
    if (message.size() != kMessageSize || message[0] != kStart || message[1] != kGamepad[0] ||
        message[2] != kGamepad[1]) {
        return std::nullopt;
    }
    switch (message[3]) {
        case kind::kButton: return decode_button(message[5]);
        case kind::kLeftJoystick: return decode_joystick(message[6]);
        case kind::kHeartbeats: return Heartbeats{};
        default: return std::nullopt;
    }
}

}  // namespace

std::vector<Command> GamepadDecoder::feed(Bytes bytes) {
    pending_.insert(pending_.end(), bytes.begin(), bytes.end());

    std::vector<Command> commands;
    std::size_t start = 0;
    while (start < pending_.size()) {
        const std::size_t length = pending_[start];
        if (pending_.size() - start - 1 < length) break;
        if (const auto command = decode_message(Bytes(pending_).subspan(start + 1, length))) {
            commands.push_back(*command);
        }
        start += 1 + length;
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(start));
    return commands;
}

}  // namespace rover
