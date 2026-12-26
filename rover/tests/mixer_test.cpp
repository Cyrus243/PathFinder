#include "drive/mixer.hpp"

#include <doctest/doctest.h>

using namespace rover;

namespace {

void check_mix(Joystick stick, double left, double right) {
    const auto speeds = mix(stick);
    CHECK(speeds.left == doctest::Approx(left));
    CHECK(speeds.right == doctest::Approx(right));
}

}  // namespace

TEST_CASE("the joystick maps to wheel speeds") {
    check_mix({0, 0}, 0, 0);
    check_mix({0, 1}, 1, 1);
    check_mix({0, -0.5}, -0.5, -0.5);
}

TEST_CASE("pushing sideways spins on the spot") {
    check_mix({-1, 0}, -1, 1);
    check_mix({0.5, 0}, 0.5, -0.5);
}

TEST_CASE("a sharp turn reverses the inner side") {
    check_mix({0.8, 0.2}, 1, -0.6);
}

TEST_CASE("speeds stay in range and keep the shape of the turn") {
    check_mix({1, 1}, 1, 0);
    check_mix({0.5, 1}, 1, 1.0 / 3);
}
