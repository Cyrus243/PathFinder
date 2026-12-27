#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "drive/drive_controller.hpp"
#include "drive/motors.hpp"
#include "net/unique_fd.hpp"

namespace rover {

// "<ns>,<left>,<right>\n": ns counts from the steady clock's start, speeds have 3 decimals.
std::string format_motor_line(Clock::time_point t, WheelSpeeds speeds);

// Tells anyone listening on a TCP port how fast the wheels turn: the current speeds on
// connecting, then one line per change (see protocol.md, "Motor feed").
// Read-only, and it never waits: a subscriber that
// falls more than kMaxBacklog bytes behind is disconnected.
class MotorFeed {
public:
    static constexpr std::size_t kMaxBacklog = 64 * 1024;

    // Port 0 picks a free one; see port().
    explicit MotorFeed(std::uint16_t port);

    MotorFeed(const MotorFeed&) = delete;
    MotorFeed& operator=(const MotorFeed&) = delete;

    std::uint16_t port() const;
    // Accepts new subscribers, without waiting.
    void poll();
    void publish(Clock::time_point t, WheelSpeeds speeds);
    std::size_t subscribers() const;

private:
    struct Subscriber {
        UniqueFd socket;
        std::string pending;
    };

    UniqueFd listener_;
    std::vector<Subscriber> subscribers_;
    std::string last_line_;  // what a new subscriber gets first
};

// Motors that also report every change to a MotorFeed.
class ReportingMotors : public Motors {
public:
    ReportingMotors(Motors& inner, MotorFeed& feed) : inner_(inner), feed_(feed) {}
    void set(WheelSpeeds speeds) override;

private:
    Motors& inner_;
    MotorFeed& feed_;
};

// Reads a MotorFeed. Never waits and never throws on network trouble: when it isn't
// connected it tries again, at most once a second, whenever read_lines() is called.
class MotorFeedClient {
public:
    // host is an IPv4 address such as "127.0.0.1".
    MotorFeedClient(std::string host, std::uint16_t port);

    bool connected() const;
    // The complete lines received since the last call, without their "\n".
    std::vector<std::string> read_lines();

private:
    void try_connect();
    void finish_connecting();
    void disconnect();

    std::string host_;
    std::uint16_t port_;
    UniqueFd socket_;
    bool connecting_ = false;
    bool connected_ = false;
    bool tried_ = false;
    Clock::time_point last_attempt_{};
    std::string partial_;
};

}  // namespace rover
