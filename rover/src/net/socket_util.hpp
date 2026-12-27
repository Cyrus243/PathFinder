#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "net/unique_fd.hpp"

namespace rover {

// Small helpers shared by the TCP servers and clients. All throw
// std::system_error on failure, except where noted.

int check(int result, const char* what);
void set_option(int fd, int level, int option, int value);
// Non-blocking, and never raises SIGPIPE when the other side has gone.
void prepare_socket(int fd);
// True for errors that only mean "try again later".
bool is_temporary(int error);
// A non-blocking listening socket on every interface. Port 0 picks a free one.
UniqueFd listen_on(std::uint16_t port);
std::uint16_t local_port(int fd);
// Sends what the socket takes right now, without waiting. Returns the number of
// bytes sent, 0 if the socket is full, or -1 if the connection is gone.
long send_some(int fd, std::span<const std::uint8_t> bytes);

}  // namespace rover
