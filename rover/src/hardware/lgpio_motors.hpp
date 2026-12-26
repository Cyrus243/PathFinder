#pragma once

#include "drive/motors.hpp"

namespace rover {

// The four motors on the Cokoino Pi Power 4WD HAT.
class LgpioMotors : public Motors {
public:
    explicit LgpioMotors(int gpiochip);
    ~LgpioMotors() override;

    LgpioMotors(const LgpioMotors&) = delete;
    LgpioMotors& operator=(const LgpioMotors&) = delete;

    void set(WheelSpeeds speeds) override;

private:
    int handle_;
};

}  // namespace rover
