#include "hardware/lgpio_motors.hpp"

#include <doctest/doctest.h>
#include <lgpio.h>

#include <map>
#include <stdexcept>

using namespace rover;

namespace {

struct FakeGpio {
    std::map<int, int> pins;
    std::map<int, float> duty;
    bool open = false;
    int failing_pin = -1;
};
FakeGpio gpio;

constexpr int kError = -1;

}  // namespace

extern "C" {
int lgGpiochipOpen(int) {
    gpio.open = true;
    return 0;  // a valid handle
}
int lgGpiochipClose(int) {
    gpio.open = false;
    return 0;
}
int lgGpioClaimOutput(int, int, int pin, int level) {
    if (pin == gpio.failing_pin) return kError;
    gpio.pins[pin] = level;
    return 0;
}
int lgGpioWrite(int, int pin, int level) {
    gpio.pins[pin] = level;
    return 0;
}
int lgTxPwm(int, int pin, float, float duty, int, int) {
    gpio.duty[pin] = duty;
    return 0;
}
const char* lguErrorText(int) {
    return "fake error";
}
}

TEST_CASE("each side drives its own motors, front ones reversed") {
    gpio = {};
    LgpioMotors motors(0);

    motors.set({1, 0.5});
    CHECK(gpio.pins == std::map<int, int>{{12, 0}, {17, 0}, {27, 1}, {22, 1}, {23, 0},
                                          {13, 0}, {24, 1}, {25, 0}, {26, 0}, {16, 1}});
    CHECK(gpio.duty[12] == doctest::Approx(90));
    CHECK(gpio.duty[13] == doctest::Approx(45));

    motors.set({-1, 0});
    CHECK(gpio.pins == std::map<int, int>{{12, 0}, {17, 1}, {27, 0}, {22, 0}, {23, 1},
                                          {13, 0}, {24, 0}, {25, 0}, {26, 0}, {16, 0}});
    CHECK(gpio.duty[12] == doctest::Approx(90));
    CHECK(gpio.duty[13] == 0);
}

TEST_CASE("the motors are turned off on exit") {
    gpio = {};
    {
        LgpioMotors motors(0);
        motors.set({1, -1});
    }
    for (const auto& [pin, level] : gpio.pins) CHECK(level == 0);
    for (const auto& [pin, duty] : gpio.duty) CHECK(duty == 0);
    CHECK_FALSE(gpio.open);
}

TEST_CASE("a pin that is already in use is reported") {
    gpio = {};
    gpio.failing_pin = 24;
    CHECK_THROWS_AS(LgpioMotors(0), std::runtime_error);
    CHECK_FALSE(gpio.open);
}
