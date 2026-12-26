#include "drive/mixer.hpp"

#include <algorithm>
#include <cmath>

namespace rover {

WheelSpeeds mix(Joystick stick) {
    const double left = stick.y + stick.x;
    const double right = stick.y - stick.x;
    // Scale both sides together, so a full-speed turn keeps its shape.
    const double scale = std::max({1.0, std::abs(left), std::abs(right)});
    return {left / scale, right / scale};
}

}  // namespace rover
