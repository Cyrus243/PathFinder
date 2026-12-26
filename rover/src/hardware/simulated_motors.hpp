#pragma once

#include <cmath>
#include <iostream>

#include "drive/motors.hpp"

namespace rover {

// Prints instead of moving, to try the program without a rover.
class SimulatedMotors : public Motors {
public:
    void set(WheelSpeeds speeds) override {
        std::cout << "motors: left " << std::lround(speeds.left * 100) << "%, right "
                  << std::lround(speeds.right * 100) << "%" << std::endl;
    }
};

}  // namespace rover
