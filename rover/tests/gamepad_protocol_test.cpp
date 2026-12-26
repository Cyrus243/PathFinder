#include "protocol/gamepad_protocol.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <variant>
#include <vector>

using namespace rover;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes message(std::uint8_t kind, std::uint8_t button, std::uint8_t joystick) {
    return {8, 0xFF, 1, 2, kind, 0, button, joystick, 0};
}

template <typename T>
T decode_one(const Bytes& bytes) {
    const auto commands = GamepadDecoder{}.feed(bytes);
    REQUIRE(commands.size() == 1);
    REQUIRE(std::holds_alternative<T>(commands[0]));
    return std::get<T>(commands[0]);
}

}  // namespace

TEST_CASE("the joystick is decoded from its angle and distance") {
    const auto forward = decode_one<Joystick>(message(3, 0, 6 << 3 | 7));
    CHECK(forward.x == doctest::Approx(0));
    CHECK(forward.y == doctest::Approx(1));

    const auto left = decode_one<Joystick>(message(3, 0, 12 << 3 | 7));
    CHECK(left.x == doctest::Approx(-1));
    CHECK(left.y == doctest::Approx(0));

    const auto centred = decode_one<Joystick>(message(3, 0, 6 << 3));
    CHECK(centred.x == 0);
    CHECK(centred.y == 0);
}

TEST_CASE("buttons are decoded") {
    CHECK(decode_one<Nudge>(message(1, 1, 0)).direction == Direction::Forward);
    CHECK(decode_one<Nudge>(message(1, 2, 0)).direction == Direction::Back);
    CHECK(decode_one<Nudge>(message(1, 4, 0)).direction == Direction::Left);
    CHECK(decode_one<Nudge>(message(1, 8, 0)).direction == Direction::Right);
    decode_one<Stop>(message(1, 16, 0));
    CHECK(decode_one<Spin>(message(1, 32, 0)).turn == Turn::Left);
    CHECK(decode_one<Spin>(message(1, 64, 0)).turn == Turn::Right);
}

TEST_CASE("the heartbeat promise is decoded") {
    decode_one<Heartbeats>(message(16, 0, 0));
}

TEST_CASE("messages may arrive in pieces or together") {
    GamepadDecoder decoder;
    const auto stop = message(1, 16, 0);
    for (std::size_t i = 0; i + 1 < stop.size(); ++i) {
        CHECK(decoder.feed(std::span(stop).subspan(i, 1)).empty());
    }
    CHECK(decoder.feed(std::span(stop).last(1)).size() == 1);

    Bytes two = stop;
    two.insert(two.end(), stop.begin(), stop.end());
    CHECK(decoder.feed(two).size() == 2);
}

TEST_CASE("unknown messages are skipped without losing the next one") {
    Bytes bytes{0, 3, 9, 9, 9};
    for (const auto& skipped : {message(2, 0, 7), message(1, 128, 0)}) {
        bytes.insert(bytes.end(), skipped.begin(), skipped.end());
    }
    const auto stop = message(1, 16, 0);
    bytes.insert(bytes.end(), stop.begin(), stop.end());
    decode_one<Stop>(bytes);
}
