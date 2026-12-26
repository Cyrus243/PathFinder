#include "hardware/lgpio_motors.hpp"

#include <lgpio.h>

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace rover {
namespace {

struct Motor {
    int forward_pin;
    int backward_pin;
};

struct Side {
    int pwm_pin;
    std::array<Motor, 2> motors;
};

// The front motors are mounted backwards, so their pins are swapped.
constexpr Side kLeft{12, {{{27, 17}, {22, 23}}}};
constexpr Side kRight{13, {{{24, 25}, {16, 26}}}};

constexpr float kPwmHz = 500;
constexpr double kMaxDutyPercent = 90;
constexpr double kDeadZone = 0.01;

int check(int result, const char* what) {
    if (result < 0) throw std::runtime_error(std::string(what) + ": " + lguErrorText(result));
    return result;
}

void claim(int handle, const Side& side) {
    check(lgGpioClaimOutput(handle, 0, side.pwm_pin, 0), "claim PWM pin");
    for (const Motor& motor : side.motors) {
        check(lgGpioClaimOutput(handle, 0, motor.forward_pin, 0), "claim motor pin");
        check(lgGpioClaimOutput(handle, 0, motor.backward_pin, 0), "claim motor pin");
    }
}

void drive(int handle, const Side& side, double speed) {
    const bool forward = speed > kDeadZone;
    const bool backward = speed < -kDeadZone;
    for (const Motor& motor : side.motors) {
        check(lgGpioWrite(handle, motor.forward_pin, forward), "write motor pin");
        check(lgGpioWrite(handle, motor.backward_pin, backward), "write motor pin");
    }
    const double duty = forward || backward ? std::abs(speed) * kMaxDutyPercent : 0;
    check(lgTxPwm(handle, side.pwm_pin, kPwmHz, static_cast<float>(duty), 0, 0), "set PWM");
}

}  // namespace

LgpioMotors::LgpioMotors(int gpiochip) : handle_(check(lgGpiochipOpen(gpiochip), "open GPIO")) {
    try {
        claim(handle_, kLeft);
        claim(handle_, kRight);
    } catch (...) {
        lgGpiochipClose(handle_);
        throw;
    }
}

LgpioMotors::~LgpioMotors() {
    try {
        set(kStopped);
    } catch (const std::exception& e) {
        std::cerr << "Could not stop the motors: " << e.what() << std::endl;
    }
    lgGpiochipClose(handle_);
}

void LgpioMotors::set(WheelSpeeds speeds) {
    drive(handle_, kLeft, speeds.left);
    drive(handle_, kRight, speeds.right);
}

}  // namespace rover
