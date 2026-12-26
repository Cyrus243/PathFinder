#include "drive/drive_controller.hpp"

#include <algorithm>
#include <variant>

#include "drive/mixer.hpp"

namespace rover {
namespace {

WheelSpeeds spin_speeds(Turn turn) {
    return turn == Turn::Left ? WheelSpeeds{-1, 1} : WheelSpeeds{1, -1};
}

WheelSpeeds nudge_speeds(Direction direction) {
    constexpr double speed = DriveController::kNudgeSpeed;
    switch (direction) {
        case Direction::Forward: return {speed, speed};
        case Direction::Back: return {-speed, -speed};
        case Direction::Left: return {-speed, speed};
        case Direction::Right: return {speed, -speed};
    }
    return kStopped;
}

}  // namespace

DriveController::DriveController(Motors& motors) : motors_(motors) {
    motors_.set(kStopped);
}

void DriveController::connect(ClientId id, Clock::time_point now) {
    apply(kStopped);
    clients_.push_back({.id = id, .last_heard = now});
}

void DriveController::disconnect(ClientId id) {
    const auto it = std::ranges::find(clients_, id, &Client::id);
    if (it == clients_.end()) return;

    const bool was_driving = &*it == &clients_.back();
    clients_.erase(it);
    if (!was_driving) return;

    apply(kStopped);
    // Whoever takes over must not set the rover off with a key already held.
    if (!clients_.empty()) clients_.back().must_let_go = clients_.back().holding;
}

void DriveController::handle(ClientId id, const Command& command, Clock::time_point now) {
    const auto it = std::ranges::find(clients_, id, &Client::id);
    if (it == clients_.end()) return;

    it->last_heard = now;
    std::visit([&](const auto& c) { on(*it, c, now); }, command);
}

void DriveController::tick(Clock::time_point now) {
    if (nudge_ends_ && now >= *nudge_ends_) apply(kStopped);

    if (clients_.empty()) return;
    const Client& driver = clients_.back();
    if (driver.sends_heartbeats && now - driver.last_heard > kHeartbeatTimeout) apply(kStopped);
}

void DriveController::on(Client& client, const Joystick& stick, Clock::time_point) {
    client.holding = stick.x != 0 || stick.y != 0;
    if (!client.holding) client.must_let_go = false;
    if (may_drive(client)) apply(mix(stick));
}

void DriveController::on(Client& client, const Spin& spin, Clock::time_point) {
    // Without heartbeats a spin is a single tap that lasts until the next command.
    if (client.sends_heartbeats) client.holding = true;
    if (may_drive(client)) apply(spin_speeds(spin.turn));
}

void DriveController::on(Client& client, const Nudge& nudge, Clock::time_point now) {
    if (!may_drive(client)) return;
    apply(nudge_speeds(nudge.direction));
    nudge_ends_ = now + kNudgeDuration;
}

void DriveController::on(Client&, const Stop&, Clock::time_point) {
    apply(kStopped);
    Client& driver = clients_.back();
    driver.must_let_go = driver.holding;
}

void DriveController::on(Client& client, const Heartbeats&, Clock::time_point) {
    client.sends_heartbeats = true;
}

bool DriveController::may_drive(const Client& client) const {
    return &client == &clients_.back() && !client.must_let_go;
}

void DriveController::apply(WheelSpeeds speeds) {
    nudge_ends_.reset();
    if (speeds == current_) return;
    motors_.set(speeds);
    current_ = speeds;
}

}  // namespace rover
