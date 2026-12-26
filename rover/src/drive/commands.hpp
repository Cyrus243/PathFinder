#pragma once

#include <variant>

namespace rover {

// What a controller can ask for, independent of how the request arrived.

// x is right, y is forward, both from -1 to 1. Centred means "let go".
struct Joystick {
    double x = 0;
    double y = 0;
};

enum class Turn { Left, Right };
struct Spin {
    Turn turn;
};

// A short move that ends by itself.
enum class Direction { Forward, Back, Left, Right };
struct Nudge {
    Direction direction;
};

struct Stop {};

// The sender promises to keep repeating its state, so silence means it is gone.
struct Heartbeats {};

using Command = std::variant<Joystick, Spin, Nudge, Stop, Heartbeats>;

}  // namespace rover
