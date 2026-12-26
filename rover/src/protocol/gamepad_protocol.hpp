#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "drive/commands.hpp"

namespace rover {

// Decodes the byte stream sent by the Android app and mac/drive.py.
// The format is described in protocol.md. Use one decoder per connection.
class GamepadDecoder {
public:
    // Returns the commands completed by these bytes. Unknown messages are skipped.
    std::vector<Command> feed(std::span<const std::uint8_t> bytes);

private:
    std::vector<std::uint8_t> pending_;
};

}  // namespace rover
