#pragma once

#include <chrono>
#include <cstdint>
#include <map>

#include "drive/drive_controller.hpp"
#include "net/unique_fd.hpp"
#include "protocol/gamepad_protocol.hpp"

namespace rover {

// Accepts controllers over TCP and passes what they send to the DriveController.
// Runs on the caller's thread: call poll() in a loop.
class ControlServer {
public:
    // Port 0 picks a free one; see port().
    ControlServer(std::uint16_t port, DriveController& controller);
    // Tells the controllers that the rover is going away.
    ~ControlServer();

    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    std::uint16_t port() const;

    // Waits up to max_wait for network activity and handles it.
    void poll(std::chrono::milliseconds max_wait);

private:
    struct Connection {
        UniqueFd socket;
        GamepadDecoder decoder;
    };

    void accept_client();
    // False once the client is gone.
    bool read_from(ClientId id, Connection& connection);

    DriveController& controller_;
    UniqueFd listener_;
    std::map<ClientId, Connection> connections_;
    ClientId next_id_ = 1;
};

}  // namespace rover
