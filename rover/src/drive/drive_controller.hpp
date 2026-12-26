#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "drive/commands.hpp"
#include "drive/motors.hpp"

namespace rover {

using Clock = std::chrono::steady_clock;
using ClientId = int;

// Decides what the motors do, given everything the connected controllers say.
//
// - The controller that connected last drives. The others can only stop it.
// - After a stop, a stick that is still held is ignored until it is let go.
// - Losing the driver stops the rover.
//
// Time is always passed in, which keeps every rule here testable.
class DriveController {
public:
    static constexpr auto kHeartbeatTimeout = std::chrono::milliseconds(500);
    static constexpr auto kNudgeDuration = std::chrono::milliseconds(300);
    static constexpr double kNudgeSpeed = 0.6;

    explicit DriveController(Motors& motors);

    void connect(ClientId id, Clock::time_point now);
    void disconnect(ClientId id);
    void handle(ClientId id, const Command& command, Clock::time_point now);

    // Ends nudges and notices a silent driver. Call this regularly.
    void tick(Clock::time_point now);

private:
    struct Client {
        ClientId id;
        Clock::time_point last_heard;
        bool sends_heartbeats = false;
        bool holding = false;       // a stick or key is being held
        bool must_let_go = false;   // ignore it until it is let go
    };

    void on(Client& client, const Joystick& stick, Clock::time_point now);
    void on(Client& client, const Spin& spin, Clock::time_point now);
    void on(Client& client, const Nudge& nudge, Clock::time_point now);
    void on(Client& client, const Stop& stop, Clock::time_point now);
    void on(Client& client, const Heartbeats& heartbeats, Clock::time_point now);

    bool may_drive(const Client& client) const;
    void apply(WheelSpeeds speeds);

    Motors& motors_;
    WheelSpeeds current_ = kStopped;
    std::optional<Clock::time_point> nudge_ends_;
    std::vector<Client> clients_;  // in the order they connected; the last one drives
};

}  // namespace rover
