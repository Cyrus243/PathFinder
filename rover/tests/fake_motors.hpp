#pragma once

#include "drive/motors.hpp"

class FakeMotors : public rover::Motors {
public:
    void set(rover::WheelSpeeds new_speeds) override { speeds = new_speeds; }
    bool stopped() const { return speeds == rover::kStopped; }

    rover::WheelSpeeds speeds{1, 1};  // so that a missing initial stop shows
};
