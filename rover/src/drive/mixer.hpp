#pragma once

#include "drive/commands.hpp"
#include "drive/motors.hpp"

namespace rover {

// Turns a joystick position into a speed for each side. Pushing fully sideways
// spins the rover on the spot.
WheelSpeeds mix(Joystick stick);

}  // namespace rover
