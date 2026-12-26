#include "drive/drive_controller.hpp"

#include <doctest/doctest.h>

#include "fake_motors.hpp"

using namespace rover;
using namespace std::chrono_literals;

namespace {

constexpr ClientId kPhone = 1;
constexpr ClientId kMac = 2;
constexpr Joystick kForward{0, 1};
constexpr Joystick kLetGo{};

struct Rover {
    FakeMotors motors;
    DriveController controller{motors};
    Clock::time_point now{};

    void connect_phone() { controller.connect(kPhone, now); }
    void connect_mac() {
        controller.connect(kMac, now);
        send(kMac, Heartbeats{});
    }
    void send(ClientId id, Command command) { controller.handle(id, command, now); }
    void wait(std::chrono::milliseconds time) {
        now += time;
        controller.tick(now);
    }
};

}  // namespace

TEST_CASE_FIXTURE(Rover, "the motors are off at startup") {
    CHECK(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "the joystick drives until it is let go") {
    connect_phone();
    send(kPhone, kForward);
    CHECK(motors.speeds == WheelSpeeds{1, 1});
    send(kPhone, kLetGo);
    CHECK(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "a phone may stay silent while its stick is held") {
    connect_phone();
    send(kPhone, kForward);
    wait(60s);
    CHECK_FALSE(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "a silent Mac stops the rover") {
    connect_mac();
    send(kMac, kForward);
    wait(500ms);
    CHECK_FALSE(motors.stopped());
    wait(1ms);
    CHECK(motors.stopped());

    SUBCASE("and it resumes when the Mac is heard again") {
        send(kMac, kForward);
        CHECK_FALSE(motors.stopped());
    }
}

TEST_CASE_FIXTURE(Rover, "losing the driver stops the rover") {
    connect_phone();
    send(kPhone, Spin{Turn::Left});
    CHECK(motors.speeds == WheelSpeeds{-1, 1});
    controller.disconnect(kPhone);
    CHECK(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "the arrows move the rover briefly") {
    connect_phone();
    send(kPhone, Nudge{Direction::Right});
    CHECK(motors.speeds.left > 0);
    CHECK(motors.speeds.right < 0);
    wait(299ms);
    CHECK_FALSE(motors.stopped());
    wait(1ms);
    CHECK(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "a nudge does not cut short the drive that follows it") {
    connect_phone();
    send(kPhone, Nudge{Direction::Forward});
    send(kPhone, kForward);
    wait(1s);
    CHECK_FALSE(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "the latest controller drives") {
    connect_phone();
    send(kPhone, kForward);
    connect_mac();
    CHECK(motors.stopped());

    SUBCASE("and the earlier one is ignored") {
        send(kPhone, kForward);
        send(kPhone, Spin{Turn::Right});
        send(kPhone, Nudge{Direction::Back});
        CHECK(motors.stopped());
    }
    SUBCASE("even when the earlier one lets go or leaves") {
        send(kMac, kForward);
        send(kPhone, kLetGo);
        CHECK_FALSE(motors.stopped());
        controller.disconnect(kPhone);
        CHECK_FALSE(motors.stopped());
    }
    SUBCASE("until it leaves") {
        send(kMac, kForward);
        controller.disconnect(kMac);
        CHECK(motors.stopped());
        send(kPhone, kForward);
        CHECK(motors.stopped());  // the stick was held all along
        send(kPhone, kLetGo);
        send(kPhone, kForward);
        CHECK_FALSE(motors.stopped());
    }
}

TEST_CASE_FIXTURE(Rover, "either controller can stop the rover, and a held key does not restart it") {
    connect_phone();
    connect_mac();
    send(kMac, kForward);

    ClientId stopper{};
    SUBCASE("the other one") { stopper = kPhone; }
    SUBCASE("the driver") { stopper = kMac; }
    send(stopper, Stop{});
    CHECK(motors.stopped());

    send(kMac, kForward);
    CHECK(motors.stopped());
    send(kMac, kLetGo);
    send(kMac, kForward);
    CHECK_FALSE(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "a phone can drive straight after stopping its spin") {
    connect_phone();
    send(kPhone, Spin{Turn::Left});
    send(kPhone, Stop{});
    CHECK(motors.stopped());
    send(kPhone, kForward);
    CHECK_FALSE(motors.stopped());
}

TEST_CASE_FIXTURE(Rover, "unknown controllers are ignored") {
    send(99, kForward);
    controller.disconnect(99);
    wait(1s);
    CHECK(motors.stopped());
}
